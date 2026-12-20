# SPDX-License-Identifier: GPL-3.0-or-later
# openrct2.mk - /apps/bin/openrct2: OpenRCT2 v0.5.8 recortado, con la libstdc++ de la D671.
#
# Las fuentes no van en git: tools/openrct2_fuentes.sh las baja, recorta y parchea en
# userland/terceros/openrct2/fuentes/ (con la zstd y nlohmann/json en terceros-incluidos/); los datos
# libres de OpenRCT2 (objetos, secuencias del título, sonidos y música) con --datos-libres, en
# datos-libres/. Sin fuentes, o sin la libstdc++ (STDCXX_OK), no se construye nada y el sistema sale igual.
#
# Lo propio del port está en userland/terceros/openrct2/sagui/: PNG y zip sin libpng ni libzip, las
# cadenas sin ICU y el programa del PC que construye g2.dat, fonts.dat, palettes.dat y tracks.dat
# desde resources/ (upstream lo hace el openrct2-cli, que aquí no se puede ejecutar al compilar).
# Los datos del RCT2 (comerciales) no pasan por aquí: van a /jogos/RCT2 desde $(INPUT_SHARE)/games/RCT2,
# solo en las imágenes privadas, como los de los demás juegos (tools/copiar_jogos.sh).
# OPENRCT2=0 lo deja fuera.

OPENRCT2 ?= 1
ORCT_DIR := userland/terceros/openrct2
ORCT_S   := $(ORCT_DIR)/fuentes
ORCT_OK  := $(if $(and $(filter 1,$(STDCXX_OK)),$(filter 1,$(OPENRCT2)),$(wildcard $(ORCT_S)/.preparado)),1)

ifeq ($(ORCT_OK),1)
ORCT_O   := $(B)/openrct2
ORCT_TI  := $(ORCT_S)/terceros-incluidos
ORCT_ZS  := $(ORCT_TI)/zstd
ORCT_ZL  := userland/terceros/zlib/fuentes

# Todo el motor y la interfaz (como el CMake de upstream: todos los .cpp; lo de otras plataformas va
# entre #ifdef) y lo nuestro, salvo el programa del PC.
ORCT_SRC := $(shell find $(ORCT_S)/src/openrct2 $(ORCT_S)/src/openrct2-ui -name '*.cpp' 2>/dev/null | LC_ALL=C sort) \
            $(filter-out %/sprites_anfitriao.cpp,$(wildcard $(ORCT_DIR)/sagui/*.cpp))
ORCT_ZSTD_SRC := $(wildcard $(ORCT_ZS)/common/*.c $(ORCT_ZS)/compress/*.c $(ORCT_ZS)/decompress/*.c)
ORCT_ZLIB_SRC := $(addprefix $(ORCT_ZL)/,adler32.c compress.c crc32.c deflate.c gzclose.c gzlib.c gzread.c gzwrite.c \
                   infback.c inffast.c inflate.c inftrees.c trees.c uncompr.c zutil.c)

# Las opciones: las de la libstdc++ (C++20, libc común) y las de upstream con las D* de la D671.
# __unix__: el SaguiOS se compila como un unix (Platform.Posix.cpp y Platform.Linux.cpp, con sus
# #ifdef __SAGUIOS__); ORCT_TLS vacío: los thread_local pasan a static (sin TLS, D671).
ORCT_DEFS := -D__unix__ -DORCT_TLS= -DDISABLE_NETWORK -DDISABLE_HTTP -DDISABLE_TTF -DDISABLE_DISCORD_RPC \
  -DDISABLE_OPENGL -DDISABLE_FLAC -DDISABLE_VORBIS -DDISABLE_VERSION_CHECKER -DJSON_HAS_FILESYSTEM=0 \
  -D_FILE_OFFSET_BITS=64 -DNDEBUG -DDOCDIR='"/apps/openrct2/doc"' -DOPENRCT2_VERSION_TAG='"v0.5.8"'
ORCT_CXXFLAGS := $(CXXFLAGS_STDCXX) -fno-char8_t $(ORCT_DEFS) -I$(ORCT_ZL) -I$(ORCT_ZS) -I$(ORCT_DIR)/sagui \
  -I$(ORCT_S)/src -isystem $(ORCT_TI) -isystem $(ORCT_S)/src/thirdparty -isystem userland/libsdl2 -w
# La zstd y la zlib, en C, como los ports de C (sin ensamblador en la zstd, sin hilos).
ORCT_CFLAGS := -m32 -march=i686 -std=gnu99 -O2 -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables \
  -ffunction-sections -fdata-sections -DNDEBUG -mfpmath=387 -fexcess-precision=standard \
  -nostdinc -I$(ORCT_ZL) -I$(LIBC_DIR) -isystem $(shell $(CC) -print-file-name=include) \
  -D_BSD_SOURCE -D_DEFAULT_SOURCE -DZSTD_DISABLE_ASM -DZSTD_NO_INTRINSICS -w

ORCT_OBJ := $(patsubst $(ORCT_DIR)/%.cpp,$(ORCT_O)/%.o,$(ORCT_SRC)) \
            $(patsubst $(ORCT_DIR)/%.c,$(ORCT_O)/%.o,$(ORCT_ZSTD_SRC)) \
            $(patsubst userland/terceros/zlib/fuentes/%.c,$(ORCT_O)/zlib/%.o,$(ORCT_ZLIB_SRC))
# Las cabeceras, por los .d que deja el compilador (-MMD): son cientos y casi ningún fichero usa la SDL.
ORCT_HDR := $(ORCT_S)/.preparado
-include $(ORCT_OBJ:.o=.d)

$(ORCT_O)/%.o: $(ORCT_DIR)/%.cpp $(ORCT_HDR) $(STDCXX_FEITO)
	@mkdir -p $(dir $@)
	env -u CPATH -u CPLUS_INCLUDE_PATH $(CXX) $(ORCT_CXXFLAGS) -MMD -MP -c -o $@ $<
# Los dos ficheros con SIMD de upstream: compilados para su extensión, solo se usan si la CPU (y el
# sistema, para AVX) la tienen (Platform::SSE41Available / AVX2Available).
$(ORCT_O)/fuentes/src/openrct2/drawing/SSE41Drawing.o: ORCT_CXXFLAGS += -msse4.1
$(ORCT_O)/fuentes/src/openrct2/drawing/AVX2Drawing.o: ORCT_CXXFLAGS += -mavx2
$(ORCT_O)/fuentes/terceros-incluidos/zstd/%.o: $(ORCT_ZS)/%.c $(ORCT_S)/.preparado
	@mkdir -p $(dir $@)
	env -u CPATH $(CC) $(ORCT_CFLAGS) -c -o $@ $<
$(ORCT_O)/zlib/%.o: $(ORCT_ZL)/%.c
	@mkdir -p $(dir $@)
	env -u CPATH $(CC) $(ORCT_CFLAGS) -DHAVE_UNISTD_H -c -o $@ $<   # unistd.h: GCC 15 no admite lseek/read implícitas (como cube.mk)

# La zlib de verdad: fuera la de NetSurf de la libc (solo gz* de lectura y un inflate de una vez).
ORCT_ENLACE := $(filter-out %/libc/zlib.o,$(STDCXX_ENLACE))
# SDL_RWops (D374) de las capas de la SDL 2.
include userland/libsdl2/sdl2_capas.mk
$(B)/userland/bin/openrct2: $(ORCT_OBJ) $(SDL2_OBJ) $(B)/userland/libsdl2/sdl2_rwops.o $(ORCT_ENLACE) userland/programa_cxx.ld
	@mkdir -p $(dir $@)
	$(LD) $(ULDFLAGS_CXX) -o $@.elf $(filter %.o %.a,$^)
	objcopy --strip-all $@.elf $@
	@$(PY) $(CHECK_ELF32) $@.elf

APPS_BINS += $(B)/userland/bin/openrct2

# El programa del PC que construye los .dat de resources/ (lo mismo que «openrct2-cli sprite build»).
ORCT_HS_SRC := $(ORCT_DIR)/sagui/sprites_anfitriao.cpp $(ORCT_DIR)/sagui/png.cpp $(ORCT_DIR)/sagui/cadenas.cpp \
  $(addprefix $(ORCT_S)/src/openrct2/,command_line/sprite/SpriteBuild.cpp command_line/sprite/SpriteFile.cpp \
  drawing/ImageImporter.cpp core/Imaging.cpp core/Json.cpp core/Path.cpp core/String.cpp core/FileStream.cpp \
  core/Guard.cpp Diagnostic.cpp core/Console.cpp core/File.cpp core/IStream.cpp core/UTF8.cpp Version.cpp \
  core/StreamBuffer.cpp)
HOSTCXX ?= g++
ORCT_HS := $(ORCT_O)/anfitriao/sprites-anfitriao
$(ORCT_HS): $(ORCT_HS_SRC) $(ORCT_HDR)
	@mkdir -p $(dir $@)
	CPATH="$(HOST_CPATH)" $(HOSTCXX) -std=gnu++20 -O1 -fno-char8_t -D__SAGUIOS__ -DORCT_TLS= -DJSON_HAS_FILESYSTEM=0 \
	  -DDISABLE_HTTP -DDISABLE_NETWORK -DDISABLE_VERSION_CHECKER -I$(ORCT_S)/src -I$(ORCT_DIR)/sagui \
	  -isystem $(ORCT_TI) -isystem $(ORCT_S)/src/thirdparty -w -o $@ $(ORCT_HS_SRC) -lz

# /apps/openrct2: los datos de OpenRCT2 (libres). Los .dat de resources/, el inglés y el español, los
# parches de escenarios y, si se bajaron (openrct2_fuentes.sh --datos-libres), objetos, secuencias,
# sonidos y música.
ORCT_RES := $(B)/openrct2-res/.feito
ORCT_LIVRES := $(wildcard $(ORCT_DIR)/datos-libres/object $(ORCT_DIR)/datos-libres/sequence $(ORCT_DIR)/datos-libres/assetpack)
$(ORCT_RES): $(ORCT_HS) $(ORCT_S)/.preparado $(ORCT_DIR)/leeme.txt $(ORCT_DIR)/LICENSE-nlohmann-json.txt $(ORCT_DIR)/openrct2.mk
	rm -rf $(B)/openrct2-res && mkdir -p $(B)/openrct2-res/language
	@for g in g2 fonts palettes tracks; do \
	  $(ORCT_HS) $(B)/openrct2-res/$$g.dat $(ORCT_S)/resources/$$g/sprites.json > /dev/null || exit 1; done
	cp $(ORCT_S)/data/language/en-GB.txt $(ORCT_S)/data/language/es-ES.txt $(B)/openrct2-res/language/
	cp -r $(ORCT_S)/data/scenario_patches $(B)/openrct2-res/
	@for d in $(ORCT_LIVRES); do cp -r "$$d" $(B)/openrct2-res/; done
	@# Nombres cortos para los que el instalador no podría copiar (RUTA_INSTALABLE de tools/mkimagem.py): OpenRCT2 conoce
	@# cada objeto por el identificador que lleva dentro, no por el nombre del fichero.
	@for f in $$(cd $(B)/openrct2-res && find . -name '*_roller_coaster_competition.parkobj'); do \
	  mv $(B)/openrct2-res/$$f $(B)/openrct2-res/$${f%_roller_coaster_competition.parkobj}_rc_comp.parkobj || exit 1; done
	@[ -n "$(ORCT_LIVRES)" ] || echo "openrct2.mk: AVISO: sin los datos libres (tools/openrct2_fuentes.sh --datos-libres): OpenRCT2 no podrá arrancar"
	mkdir -p $(B)/openrct2-res/doc
	cp $(ORCT_DIR)/leeme.txt $(B)/openrct2-res/leeme.txt
	cp $(ORCT_S)/licence.txt $(ORCT_S)/contributors.md $(ORCT_S)/distribution/changelog.txt $(ORCT_S)/distribution/readme.txt $(B)/openrct2-res/doc/
	cp $(ORCT_TI)/zstd/LICENSE $(B)/openrct2-res/doc/LICENSE-zstd.txt
	cp $(ORCT_DIR)/LICENSE-nlohmann-json.txt $(B)/openrct2-res/doc/
	@touch $@
APPS_RECURSOS += openrct2:$(B)/openrct2-res
APPS_RECURSOS_DEP += $(ORCT_RES)
endif
