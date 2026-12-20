# SPDX-License-Identifier: GPL-3.0-or-later
# luanti.mk - /apps/bin/luanti: Luanti 5.18.1 (antes Minetest) sobre SDL 2 y SaguiGL ES 2.0, PRUEBA DE VIABILIDAD (D675).
#
# Apagado por defecto: «make LUANTI=1» lo compila (hacen falta tools/luanti_fuentes.sh y la libstdc++ de la D671). Sin él, o
# sin las fuentes, la imagen sale igual. Las fuentes no van en git; lo propio está en userland/terceros/luanti/sagui/ y los
# cambios del upstream en parches/. Sin cURL (lista de servidores y ContentDB) ni libzip; sonido y traducciones con lo de sagui/.
LUANTI ?= 0
LT_DIR := userland/terceros/luanti
LT_S   := $(LT_DIR)/fuentes
LT_OK  := $(if $(and $(filter 1,$(STDCXX_OK)),$(filter 1,$(LUANTI)),$(wildcard $(LT_S)/.preparado)),1)

ifeq ($(LT_OK),1)
LT_O   := $(B)/luanti
LT_TI  := $(LT_S)/terceros-incluidos
LT_ZL  := userland/terceros/zlib/fuentes
LT_FT  := $(LT_TI)/freetype

# Como el CMake de upstream con BUILD_CLIENT=1, ENABLE_GLES2=1 y ENABLE_SOUND=1: todo src/ menos lo de otras plataformas
# y las bases de datos que no hay (el sonido va con OpenAL y vorbisfile propios, sagui/openal_sagui.cpp y vorbisfile_sagui.cpp); de IrrlichtMt, el dispositivo SDL y el controlador unificado con su ES 2.
LT_FORA := $(LT_S)/src/porting_android.cpp $(LT_S)/src/catch.cpp \
  $(LT_S)/src/settings_translation_file.cpp
LT_SRC := $(filter-out $(LT_FORA),$(shell find $(LT_S)/src -name '*.cpp' 2>/dev/null | LC_ALL=C sort))
LT_IRR_FORA := $(addprefix $(LT_S)/irr/src/,CImageLoaderPNG.cpp CImageLoaderJPG.cpp CImageWriterPNG.cpp CImageWriterJPG.cpp \
  COpenGLDriver.cpp COpenGLCacheHandler.cpp COpenGLSLMaterialRenderer.cpp COpenGLExtensionHandler.cpp)
LT_IRR := $(filter-out $(LT_IRR_FORA),$(wildcard $(LT_S)/irr/src/*.cpp $(LT_S)/irr/src/OpenGL/*.cpp $(LT_S)/irr/src/OpenGLES2/*.cpp))
LT_LIB := $(LT_S)/lib/jsoncpp/jsoncpp.cpp $(LT_S)/lib/bitop/bit.cpp $(wildcard $(LT_DIR)/sagui/*.cpp)
# La Lua de Luanti es C que se compila como C++ (los errores son excepciones, no longjmp).
LT_LUA := $(filter-out %/lua.c %/luac.c %/print.c,$(wildcard $(LT_S)/lib/lua/src/*.c)) $(LT_S)/lib/lstrpack/lstrpack.c
LT_C   := $(LT_S)/lib/gmp/mini-gmp.c \
  $(addprefix $(LT_FT)/src/,autofit/autofit.c base/ftbase.c base/ftbbox.c base/ftbitmap.c base/ftdebug.c base/ftglyph.c \
    base/ftinit.c base/ftmm.c base/ftsynth.c base/ftsystem.c gzip/ftgzip.c psnames/psnames.c raster/raster.c sfnt/sfnt.c smooth/smooth.c \
    truetype/truetype.c) \
  $(wildcard $(LT_TI)/zstd/common/*.c $(LT_TI)/zstd/compress/*.c $(LT_TI)/zstd/decompress/*.c)
LT_ZLIB := $(addprefix $(LT_ZL)/,adler32.c compress.c crc32.c deflate.c gzclose.c gzlib.c gzread.c gzwrite.c \
  infback.c inffast.c inflate.c inftrees.c trees.c uncompr.c zutil.c)

# Con SSE2, como upstream en 32 bits (la generación del mapa depende del redondeo) y como la libsgl (ya la exige).
LT_SSE  := -msse2 -mfpmath=sse -mstackrealign
LT_DEFS := -D_IRR_POSIX_API_ -D_IRR_COMPILE_WITH_SDL_DEVICE_ -D_IRR_COMPILE_WITH_OGLES2_ -DUSE_CMAKE_CONFIG_H -DMT_BUILDTARGET=1 \
  -DNDEBUG -D_FILE_OFFSET_BITS=64
LT_INC  := -I$(LT_DIR)/sagui/inc -I$(LT_DIR)/sagui -I$(LT_O)/gerado -I$(LT_S)/src -I$(LT_S)/src/script -I$(LT_S)/irr/include \
  -I$(LT_S)/irr/src -I$(LT_S)/lib/lua/src -I$(LT_S)/lib/jsoncpp -I$(LT_S)/lib/gmp -I$(LT_S)/lib/bitop -I$(LT_S)/lib/lstrpack \
  -I$(LT_S)/lib/tiniergltf -I$(LT_TI)/zstd -I$(LT_FT)/include -I$(LT_ZL) -Iuserland/terceros/sqlite \
  -Iuserland/terceros/stbimage -Iuserland/libsdl2
LT_CXXFLAGS := $(LT_INC) $(filter-out -std=gnu++20 -mfpmath=387 -fexcess-precision=standard,$(CXXFLAGS_STDCXX)) -std=gnu++17 $(LT_SSE) -fno-math-errno \
  -fno-trapping-math -fno-signed-zeros $(LT_DEFS) -include $(LT_DIR)/sagui/anchos.h -w
LT_CFLAGS := -m32 -march=i686 -std=gnu11 -O2 -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables \
  -ffunction-sections -fdata-sections $(LT_SSE) -nostdinc -I$(LT_DIR)/sagui/inc -I$(LT_DIR)/sagui -I$(LT_O)/gerado -I$(LT_ZL) -I$(LT_FT)/include \
  -I$(LT_TI)/zstd -I$(LIBC_DIR) -isystem $(shell $(CC) -print-file-name=include) -D_BSD_SOURCE -D_DEFAULT_SOURCE -DNDEBUG \
  -DFT2_BUILD_LIBRARY -DFT_CONFIG_OPTION_SYSTEM_ZLIB '-DFT_CONFIG_MODULES_H="ftmodule_sagui.h"' -DUSE_CMAKE_CONFIG_H -DZSTD_DISABLE_ASM -DZSTD_NO_INTRINSICS -w

LT_OBJ := $(patsubst $(LT_DIR)/%.cpp,$(LT_O)/%.o,$(LT_SRC) $(LT_IRR) $(LT_LIB)) $(LT_O)/gerado/builtin_files.o \
  $(patsubst $(LT_DIR)/%.c,$(LT_O)/%.o,$(LT_LUA) $(LT_C)) $(patsubst $(LT_ZL)/%.c,$(LT_O)/zlib/%.o,$(LT_ZLIB))
LT_HDR := $(LT_S)/.preparado $(LT_O)/gerado/cmake_config.h $(wildcard $(LT_DIR)/sagui/*.h $(LT_DIR)/sagui/inc/* $(LT_DIR)/sagui/inc/*/*)
-include $(LT_OBJ:.o=.d)

# Lo que escribe el CMake de upstream: cmake_config.h, la versión y las sumas de builtin/ (el motor las comprueba).
$(LT_O)/gerado/cmake_config.h: $(LT_DIR)/sagui/gerar.py $(LT_S)/.preparado
	@mkdir -p $(dir $@)
	$(PY) $< $(LT_S) $(dir $@)
$(LT_O)/gerado/builtin_files.cpp: $(LT_O)/gerado/cmake_config.h ;
$(LT_O)/gerado/builtin_files.o: $(LT_O)/gerado/builtin_files.cpp $(STDCXX_FEITO)
	env -u CPATH -u CPLUS_INCLUDE_PATH $(CXX) $(LT_CXXFLAGS) -c -o $@ $<

$(LT_O)/%.o: $(LT_DIR)/%.cpp $(LT_HDR) $(STDCXX_FEITO)
	@mkdir -p $(dir $@)
	env -u CPATH -u CPLUS_INCLUDE_PATH $(CXX) $(LT_CXXFLAGS) -MMD -MP -c -o $@ $<
$(patsubst $(LT_DIR)/%.c,$(LT_O)/%.o,$(LT_LUA)): $(LT_O)/%.o: $(LT_DIR)/%.c $(LT_HDR) $(STDCXX_FEITO)
	@mkdir -p $(dir $@)
	env -u CPATH -u CPLUS_INCLUDE_PATH $(CXX) -x c++ $(LT_CXXFLAGS) -DLUA_USE_POSIX -MMD -MP -c -o $@ $<
$(patsubst $(LT_DIR)/%.c,$(LT_O)/%.o,$(LT_C)): $(LT_O)/%.o: $(LT_DIR)/%.c $(LT_HDR)
	@mkdir -p $(dir $@)
	env -u CPATH $(CC) $(LT_CFLAGS) -c -o $@ $<
$(LT_O)/zlib/%.o: $(LT_ZL)/%.c $(LT_HDR)
	@mkdir -p $(dir $@)
	env -u CPATH $(CC) $(LT_CFLAGS) -DHAVE_UNISTD_H -c -o $@ $<   # unistd.h: GCC 15 no admite lseek implícita (como cube.mk)

# La SQLite del sistema va sin hilos (SQLITE_THREADSAFE=0): aquí la usan a la vez el servidor y los hilos que generan el mapa;
# los cerrojos los pone sagui/sqlite_cerrojos.cpp.
$(LT_O)/sqlite3_hilos.o: userland/terceros/sqlite/sqlite3.c $(LT_DIR)/luanti.mk
	@mkdir -p $(dir $@)
	env -u CPATH $(CC) $(SQFLAGS) -w -nostdinc -isystem $(shell $(CC) -print-file-name=include) -I$(LIBC_DIR) \
	  $(filter-out -DSQLITE_THREADSAFE=0,$(SQLITE_DEFS)) -DSQLITE_THREADSAFE=1 -c -o $@ $<

include userland/libsdl2/sdl2_capas.mk
# La zlib de verdad: fuera la de NetSurf de la libc (como OpenRCT2).
$(B)/userland/bin/luanti: $(LT_OBJ) $(SDL2_OBJ) $(SDL2GL_OBJ) $(B)/userland/libsdl2/sdl2_rwops.o $(B)/userland/libsdl2/sdl2_vorbis.o $(SGL2_OBJ) \
    $(B)/userland/libtls/sha256.o $(LT_O)/sqlite3_hilos.o $(filter-out %/sqlite3.o,$(SQLITE_OBJ)) \
    $(filter-out %/libc/zlib.o,$(STDCXX_ENLACE)) userland/programa_cxx.ld
	@mkdir -p $(dir $@)
	$(LD) $(ULDFLAGS_CXX) -o $@.elf $(filter %.o %.a,$^)
	@if readelf -lW $@.elf | grep -q ' TLS '; then echo 'luanti: queda un thread_local (no hay TLS en SaguiOS)'; rm -f $@.elf; exit 1; fi
	objcopy --strip-all $@.elf $@
	@$(PY) $(CHECK_ELF32) $@.elf
APPS_BINS += $(B)/userland/bin/luanti

# /apps/luanti: builtin, sombreadores, texturas, letras y el juego de desarrollo (devtest), todo del propio Luanti.
# D675: y VoxeLibre (tools/voxelibre_fuentes.sh; sin él, solo devtest), que pasa a ser el juego de serie del menú.
LT_VL  := $(LT_DIR)/voxelibre
LT_RES := $(B)/luanti-res/.feito
$(LT_RES): $(LT_S)/.preparado $(wildcard $(LT_VL)/.preparado) $(LT_DIR)/leeme.txt $(LT_DIR)/luanti.mk $(LT_DIR)/datos/minetest.conf $(LT_DIR)/datos/medir.sh
	rm -rf $(B)/luanti-res && mkdir -p $(B)/luanti-res/client $(B)/luanti-res/doc $(B)/luanti-res/games
	cp -r $(LT_S)/builtin $(LT_S)/fonts $(LT_S)/textures $(B)/luanti-res/
	cp -r $(LT_S)/client/shaders $(B)/luanti-res/client/
	cp -r $(LT_S)/games/devtest $(B)/luanti-res/games/
	for l in es pt_BR; do mkdir -p $(B)/luanti-res/locale/$$l/LC_MESSAGES && cp $(LT_S)/po/$$l/luanti.po $(B)/luanti-res/locale/$$l/LC_MESSAGES/; done
	cp $(LT_DIR)/datos/minetest.conf $(LT_DIR)/datos/medir.sh $(LT_DIR)/leeme.txt $(B)/luanti-res/
	cp $(LT_S)/LICENSE.txt $(LT_S)/COPYING.LESSER $(B)/luanti-res/doc/
	cp $(LT_FT)/docs/FTL.TXT $(B)/luanti-res/doc/LICENSE-freetype.txt
	cp $(LT_TI)/zstd/LICENSE $(B)/luanti-res/doc/LICENSE-zstd.txt
	cp $(LT_S)/lib/lua/COPYRIGHT $(B)/luanti-res/doc/LICENSE-lua.txt
	if [ -f $(LT_VL)/.preparado ]; then \
	  cp -r $(LT_VL)/mineclone2 $(B)/luanti-res/games/ && \
	  printf '%s\n' '# D675: VoxeLibre, el juego de serie (luanti.mk)' 'default_game = mineclone2' 'menu_last_game = mineclone2' >> $(B)/luanti-res/minetest.conf; \
	else echo 'luanti: sin VoxeLibre (tools/voxelibre_fuentes.sh): solo devtest'; fi
	find $(B)/luanti-res -name CMakeLists.txt -delete
	@touch $@
APPS_RECURSOS += luanti:$(B)/luanti-res
APPS_RECURSOS_DEP += $(LT_RES)
endif
