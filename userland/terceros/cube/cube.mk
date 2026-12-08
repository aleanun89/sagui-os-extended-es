# SPDX-License-Identifier: zlib
# cube.mk - cómo se compila /apps/bin/cube (D543): el motor y juego Cube (agosto de 2005).
#
# Cube (Wouter van Oortmerssen, https://cubeengine.com/) es C++ con licencia zlib (el código;
# los datos del juego NO, ver docs/cube.md y docs/terceros.md). Sus fuentes (jogo/src) llevan
# unas pocas marcas «SAGUI» (la zlib exige marcar lo modificado, ORIGEN.md); ENet (jogo/enet,
# MIT) va tal cual. Lo nuestro, reutilizable por otros ports:
#   - userland/libglcompat: OpenGL 1.x de escritorio (glBegin/glEnd, listas, GLU) sobre ES 1.1;
#   - userland/libsdl12sobre2: la SDL 1.2 de los juegos con OpenGL, sobre la SDL 2 del sistema;
#   - y aquí, el lanzador (plataforma/principal_cube.c).
# El dibujo es SaguiGL (OpenGL ES 1.1): por la CPU o, si hay, por la GPU, como Brumacanto.
# Entra también en la variante sin GPL (zlib/MIT). CUBE=0 lo deja fuera.

CB_DIR := userland/terceros/cube
CB_J   := $(CB_DIR)/jogo
CB_S   := $(CB_J)/src
CB_O   := $(B)/$(CB_DIR)
GC_DIR := userland/libglcompat
S12_DIR := userland/libsdl12sobre2
ZL_S   ?= userland/terceros/zlib/fuentes

CB_SRC := $(addprefix $(CB_S)/,$(addsuffix .cpp, client clientextras clientgame clients2c command console editing \
  entities main menus monster physics rendercubes renderextras rendergl rendermd2 renderparticles rendertext \
  rndmap savegamedemo server serverbrowser serverms serverutil sound tools weapon world worldio worldlight \
  worldocull worldrender))
CB_OBJ := $(patsubst $(CB_S)/%.cpp,$(CB_O)/src/%.o,$(CB_SRC))
CB_ENET := $(addprefix $(CB_J)/enet/,callbacks.c host.c list.c memory.c packet.c peer.c protocol.c unix.c)
CB_ENET_OBJ := $(patsubst $(CB_J)/enet/%.c,$(CB_O)/enet/%.o,$(CB_ENET))
CB_ZLIB := $(addprefix $(ZL_S)/,adler32.c crc32.c deflate.c gzclose.c gzlib.c gzread.c gzwrite.c \
  inflate.c inftrees.c inffast.c trees.c zutil.c)
CB_ZLIB_OBJ := $(patsubst $(ZL_S)/%.c,$(CB_O)/zlib/%.o,$(CB_ZLIB))
CB_HDR := $(wildcard $(CB_S)/*.h $(CB_J)/enet/include/enet/*.h) $(wildcard $(GC_DIR)/GL/*.h $(S12_DIR)/*.h \
  userland/libsdl2/*.h userland/inc/GLES/*.h) $(CB_DIR)/cube.mk

# Las banderas de C++ (como el resto de ports): la zlib real antes que la de la libc (que solo lee).
CB_CXXFLAGS := -I$(ZL_S) $(CXXFLAGS_SAGUI) -O2 -fsigned-char -fpermissive -DSAGUI_CUBE \
  -I$(S12_DIR) -Iuserland/libsdl2 -I$(GC_DIR) -Iuserland/inc -I$(CB_J)/enet/include -w
$(CB_OBJ): $(CB_O)/src/%.o: $(CB_S)/%.cpp $(CB_HDR) $(CXXRT_HDR) $(CXXRT_ENVOLT)/.feito
	@mkdir -p $(dir $@)
	$(CXX) $(CB_CXXFLAGS) -c -o $@ $<

# C: ENet, zlib, la capa de OpenGL 1.x, la de SDL 1.2 y el lanzador, con la x87 y los textos en Latin-1.
CB_CFLAGS := -m32 -march=i686 -std=gnu11 -O2 \
  -ffreestanding -fno-builtin -nostdlib -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables \
  -ffunction-sections -fdata-sections -DNDEBUG -fcommon \
  -mfpmath=387 -fexcess-precision=standard \
  -nostdinc -I$(ZL_S) -I$(LIBC_DIR) -isystem $(shell $(CC) -print-file-name=include) \
  -D_BSD_SOURCE -D_DEFAULT_SOURCE -Iuserland/inc -idirafter kernel/inc \
  -I$(CB_J)/enet/include -I$(S12_DIR) -Iuserland/libsdl2 -I$(GC_DIR) -DHAS_FCNTL -DHAS_SOCKLEN_T -DHAS_POLL
$(CB_ENET_OBJ): $(CB_O)/enet/%.o: $(CB_J)/enet/%.c $(CB_HDR) $(LIBC_HDR)
	@mkdir -p $(dir $@)
	env -u CPATH -u C_INCLUDE_PATH $(CC) $(CB_CFLAGS) -w -c -o $@ $<
$(CB_ZLIB_OBJ): $(CB_O)/zlib/%.o: $(ZL_S)/%.c $(LIBC_HDR)
	@mkdir -p $(dir $@)
	env -u CPATH -u C_INCLUDE_PATH $(CC) $(CB_CFLAGS) -w -DHAVE_UNISTD_H -c -o $@ $<   # unistd.h: GCC 15 no admite read/close implícitas
CB_GC_OBJ := $(CB_O)/glcompat.o
$(CB_GC_OBJ): $(GC_DIR)/glcompat.c $(CB_HDR) $(LIBC_HDR)
	@mkdir -p $(dir $@)
	env -u CPATH -u C_INCLUDE_PATH $(CC) $(CB_CFLAGS) -finput-charset=UTF-8 -fexec-charset=ISO-8859-1 -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -c -o $@ $<
CB_S12_OBJ := $(CB_O)/sdl12_sobre2.o
$(CB_S12_OBJ): $(S12_DIR)/sdl12_sobre2.c $(CB_HDR) $(LIBC_HDR)
	@mkdir -p $(dir $@)
	env -u CPATH -u C_INCLUDE_PATH $(CC) $(CB_CFLAGS) -finput-charset=UTF-8 -fexec-charset=ISO-8859-1 -Wall -Wextra -Wno-unused-parameter -c -o $@ $<
# El lanzador y la ventana de descarga de los datos originales (descarga_cube.c: wget del sistema, SHA-256 y tar.gz de la libsagui).
CB_LANC_OBJ := $(CB_O)/principal_cube.o $(CB_O)/descarga_cube.o
$(CB_LANC_OBJ): $(CB_O)/%.o: $(CB_DIR)/plataforma/%.c $(CB_DIR)/plataforma/descarga_cube.h $(CB_HDR) $(LIBC_HDR) $(USER_HDR)
	@mkdir -p $(dir $@)
	env -u CPATH -u C_INCLUDE_PATH $(CC) $(CB_CFLAGS) -I$(CB_DIR)/plataforma -finput-charset=UTF-8 -fexec-charset=ISO-8859-1 -Wall -Wextra -Wno-unused-parameter -c -o $@ $<

include userland/libsdl2/sdl2_capas.mk

# SaguiGL va con SSE2 (SGL_FLAGS en el Makefile); el juego, con la x87, lo llama por la pila (cdecl).
$(B)/userland/bin/cube: $(CB_OBJ) $(CB_ENET_OBJ) $(CB_ZLIB_OBJ) $(CB_GC_OBJ) $(CB_S12_OBJ) $(CB_LANC_OBJ) \
    $(SDL2_OBJ) $(B)/userland/libsdl2/sdl2_image.o $(B)/userland/libsdl2/sdl2_rwops.o $(B)/userland/libsdl2/sdl2_mixer.o $(B)/userland/libsdl2/sdl2_vorbis.o $(SDL2GL_OBJ) $(B)/userland/libsgl/sgl.o $(B)/userland/libsgl/sgl_fixo.o $(B)/userland/libsgl/sgl_egl.o \
    $(CXXRT_OBJ) $(filter-out %/libc/zlib.o,$(LIBC_OBJ)) $(QJS_LIBM) $(LIBSAGUI_OBJ) $(B)/userland/libtls/sha256.o userland/programa_cxx.ld
	@mkdir -p $(dir $@)
	$(LD) $(ULDFLAGS_CXX) -o $@.elf $(filter %.o,$^)
	objcopy --strip-all $@.elf $@
	@$(PY) $(CHECK_ELF32) $@.elf
APPS_BINS += $(B)/userland/bin/cube

# Lo que va a /apps/cube: las licencias y cómo conseguir los datos.
CB_RECURSOS := $(B)/cube-res/.feito
$(CB_RECURSOS): $(CB_DIR)/LICENSE-zlib.txt $(CB_J)/enet/LICENSE $(CB_DIR)/datos-leeme.txt
	rm -rf $(B)/cube-res && mkdir -p $(B)/cube-res
	cp $(CB_DIR)/LICENSE-zlib.txt $(B)/cube-res/LICENSE-zlib.txt
	cp $(CB_J)/enet/LICENSE $(B)/cube-res/LICENSE-enet.txt
	cp $(CB_DIR)/datos-leeme.txt $(B)/cube-res/leeme.txt
	@touch $@
APPS_RECURSOS += cube:$(B)/cube-res
