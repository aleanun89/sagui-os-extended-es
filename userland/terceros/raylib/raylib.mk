# SPDX-License-Identifier: GPL-3.0-only
# raylib.mk - cómo se compila raylib 5.5 y sus ejemplos (D639). Lo incluye el Makefile principal. RAYLIB=0 lo deja fuera.
#
# raylib (https://www.raylib.com/, Ramon Santamaria y colaboradores, licencia zlib, LICENSE-zlib.txt) es una biblioteca de C99
# para juegos. Aquí va con la plataforma nueva PLATFORM_SAGUIOS (plataforma de ventana y entrada: fuentes/platforms/rcore_saguios.c
# y plataforma/saguios_janela.c sobre la libsagui) y el camino de gráficos GRAPHICS_API_OPENGL_ES2 sobre la SaguiGL 2.0
# (userland/libsgl, EGL). Es C: no necesita el compilador de C++. La biblioteca se junta en build/raylib/libraylib.a y
# cada ejemplo oficial (ejemplos/, sin tocar) es un programa de /apps/bin; sus recursos van a /apps/raylib/resources.
#
# Sonido: raudio con miniaudio; su dispositivo es el nulo de miniaudio conectado a audio_escrever (ver docs/decisoes.md D639).

RL_DIR := userland/terceros/raylib
RL_S   := $(RL_DIR)/fuentes
RL_MOD := rcore rshapes rtextures rtext rmodels raudio utils
RL_OBJ := $(addprefix $(B)/$(RL_S)/,$(addsuffix .o,$(RL_MOD)))
RL_PLAT_OBJ := $(B)/$(RL_DIR)/plataforma/saguios_janela.o $(B)/$(RL_DIR)/plataforma/matematica_extra.o
RL_HDR := $(wildcard $(RL_DIR)/ejemplos/*.h $(RL_DIR)/raygui/src/*.h $(RL_DIR)/raygui/examples/styles/*.h $(RL_S)/*.h $(RL_S)/external/*.h $(RL_S)/platforms/*.c) $(LIBC_HDR) $(SGL2_HDR)

# Fase 1 (D639): los ocho primeros. Fase 2: 2D, texto, texturas generadas, mallas, sombreadores GLSL ES 1.00, sonido de ficheros CC0,
# el instanciado (VAO e instanciado de la SaguiGL) y raygui (controls_test_suite, en raygui/examples).
RL_EJEMPLOS := core_basic_window shapes_basic_shapes textures_logo_raylib text_raylib_fonts core_3d_camera_first_person models_geometric_shapes audio_raw_stream core_input_mouse \
  audio_sound_loading audio_music_stream shapes_colors_palette shapes_bouncing_ball core_2d_camera core_input_keys text_format_text \
  models_mesh_generation models_rlgl_solar_system textures_image_generation shaders_basic_lighting shaders_eratosthenes shaders_mesh_instancing core_window_letterbox
RL_EJEMPLOS_RG := controls_test_suite
RL_BINS := $(addprefix $(B)/userland/bin/rl_,$(RL_EJEMPLOS) $(RL_EJEMPLOS_RG)) $(B)/userland/bin/raylib $(B)/userland/bin/rfxgen

# Como el resto de los terceros en C: libc de SaguiOS, x87 (D208), sin cabeceras del anfitrión (D191).
RL_BASE := -m32 -march=i686 -std=gnu11 -O2 -ffreestanding -fno-builtin -nostdlib -fno-pic -fno-pie \
  -fno-stack-protector -fno-asynchronous-unwind-tables -ffunction-sections -fdata-sections -DNDEBUG -w \
  -mfpmath=387 -fexcess-precision=standard -fno-strict-aliasing \
  -nostdinc -isystem $(shell $(CC) -print-file-name=include) -I$(LIBC_DIR) -Iuserland/inc -idirafter kernel/inc
RL_DEFS := -DPLATFORM_SAGUIOS -DGRAPHICS_API_OPENGL_ES2 \
  -DMA_NO_ALSA -DMA_NO_PULSEAUDIO -DMA_NO_OSS -DMA_NO_SNDIO -DMA_NO_AUDIO4 -DMA_NO_WEBAUDIO -DMA_NO_COREAUDIO -DMA_NO_AAUDIO -DMA_NO_OPENSL -DMA_NO_THREAD_PRIORITY
RL_FLAGS := $(RL_BASE) $(RL_DEFS) -I$(RL_S) -I$(RL_S)/external -I$(RL_DIR)/plataforma -I$(RL_DIR)/plataforma/inc -I$(RL_DIR)/ejemplos

$(B)/$(RL_S)/%.o: $(RL_S)/%.c $(RL_HDR) $(RL_DIR)/raylib.mk
	@mkdir -p $(dir $@)
	$(CC) $(RL_FLAGS) -c -o $@ $<
# Lo nuestro: lleva las cabeceras de la libsagui y los textos en Latin-1, como el resto del userland.
$(B)/$(RL_DIR)/plataforma/%.o: $(RL_DIR)/plataforma/%.c $(RL_DIR)/plataforma/saguios_janela.h $(LIBC_HDR) $(USER_HDR) $(RL_DIR)/raylib.mk
	@mkdir -p $(dir $@)
	$(CC) $(RL_BASE) -I$(RL_DIR)/plataforma -finput-charset=UTF-8 -fexec-charset=ISO-8859-1 -Wall -Wextra -Wno-unused-parameter -c -o $@ $<
$(B)/$(RL_DIR)/ejemplos/%.o: $(RL_DIR)/ejemplos/%.c $(RL_S)/raylib.h $(LIBC_HDR) $(RL_DIR)/raylib.mk
	@mkdir -p $(dir $@)
	$(CC) $(RL_FLAGS) -c -o $@ $<

# raygui (zlib, cabecera única): el ejemplo oficial controls_test_suite sin tocar
$(B)/$(RL_DIR)/ejemplos/controls_test_suite.o: $(RL_DIR)/raygui/examples/controls_test_suite/controls_test_suite.c $(RL_HDR) $(RL_DIR)/raylib.mk
	@mkdir -p $(dir $@)
	$(CC) $(RL_FLAGS) -c -o $@ $<

RL_LIB := $(B)/raylib/libraylib.a
$(RL_LIB): $(RL_OBJ)
	@mkdir -p $(dir $@)
	@rm -f $@
	ar rcs $@ $^

$(B)/userland/bin/rl_%: $(B)/$(RL_DIR)/ejemplos/%.o $(B)/$(RL_DIR)/plataforma/principal_raylib.o $(RL_LIB) $(RL_PLAT_OBJ) $(SGL2_OBJ) $(LIBC_OBJ) $(QJS_LIBM) $(LIBSAGUI_OBJ) userland/programa.ld
	@mkdir -p $(dir $@)
	$(LD) $(ULDFLAGS) -o $@.elf $(B)/$(RL_DIR)/ejemplos/$*.o $(B)/$(RL_DIR)/plataforma/principal_raylib.o $(RL_PLAT_OBJ) $(RL_LIB) $(filter-out %.a,$(filter %.o,$(SGL2_OBJ) $(LIBC_OBJ) $(QJS_LIBM) $(LIBSAGUI_OBJ)))
	objcopy --strip-all $@.elf $@
	@$(PY) $(CHECK_ELF32) $@.elf

# El lanzador /apps/bin/raylib: un programa de la libsagui (sin la biblioteca raylib)
$(B)/$(RL_DIR)/plataforma/lanzador_raylib.o: $(RL_DIR)/plataforma/lanzador_raylib.c $(LIBC_HDR) $(USER_HDR) $(RL_DIR)/raylib.mk
	@mkdir -p $(dir $@)
	$(CC) $(RL_BASE) -finput-charset=UTF-8 -fexec-charset=ISO-8859-1 -Wall -Wextra -Wno-unused-parameter -c -o $@ $<
$(B)/userland/bin/raylib: $(B)/$(RL_DIR)/plataforma/lanzador_raylib.o $(LIBC_OBJ) $(LIBSAGUI_OBJ) userland/programa.ld
	@mkdir -p $(dir $@)
	$(LD) $(ULDFLAGS) -o $@.elf $(filter %.o,$^)
	objcopy --strip-all $@.elf $@
	@$(PY) $(CHECK_ELF32) $@.elf

# rFXGen (zlib, Ramon Santamaria): generador de efectos de sonido, hecho con raylib y raygui. Sin diálogos nativos (tinyfiledialogs):
# CUSTOM_MODAL_DIALOGS, los cuadros de texto de raygui que usa también su versión web. Guarda y abre en $HOME.
RFX_DIR := $(RL_DIR)/rfxgen/src
$(B)/$(RL_DIR)/rfxgen/rfxgen.o: $(RFX_DIR)/rfxgen.c $(wildcard $(RFX_DIR)/*.h $(RFX_DIR)/external/*.h $(RFX_DIR)/styles/*.h) $(RL_HDR) $(RL_DIR)/raylib.mk
	@mkdir -p $(dir $@)
	$(CC) $(RL_FLAGS) -DCUSTOM_MODAL_DIALOGS -I$(RFX_DIR) -I$(RFX_DIR)/external -c -o $@ $<
$(B)/$(RL_DIR)/plataforma/principal_herramienta.o: $(RL_DIR)/plataforma/principal_herramienta.c $(LIBC_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(RL_BASE) -c -o $@ $<
$(B)/userland/bin/rfxgen: $(B)/$(RL_DIR)/rfxgen/rfxgen.o $(B)/$(RL_DIR)/plataforma/principal_herramienta.o $(RL_LIB) $(RL_PLAT_OBJ) $(SGL2_OBJ) $(LIBC_OBJ) $(QJS_LIBM) $(LIBSAGUI_OBJ) userland/programa.ld
	@mkdir -p $(dir $@)
	$(LD) $(ULDFLAGS) -o $@.elf $(B)/$(RL_DIR)/rfxgen/rfxgen.o $(B)/$(RL_DIR)/plataforma/principal_herramienta.o $(RL_PLAT_OBJ) $(RL_LIB) $(filter-out %.a,$(filter %.o,$(SGL2_OBJ) $(LIBC_OBJ) $(QJS_LIBM) $(LIBSAGUI_OBJ)))
	objcopy --strip-all $@.elf $@
	@$(PY) $(CHECK_ELF32) $@.elf

RL_RECURSOS := $(B)/raylib-res/.feito
$(RL_RECURSOS): $(RL_DIR)/LICENSE-zlib.txt $(RL_DIR)/ORIGEN.md $(RL_DIR)/raygui/LICENSE-zlib.txt $(RL_DIR)/rfxgen/LICENSE-zlib.txt $(shell find $(RL_DIR)/ejemplos/resources -type f)
	@rm -rf $(B)/raylib-res; mkdir -p $(B)/raylib-res
	cp -r $(RL_DIR)/ejemplos/resources $(B)/raylib-res/resources
	cp $(RL_DIR)/LICENSE-zlib.txt $(B)/raylib-res/COPYING
	cp $(RL_DIR)/raygui/LICENSE-zlib.txt $(B)/raylib-res/COPYING-raygui
	cp $(RL_DIR)/rfxgen/LICENSE-zlib.txt $(B)/raylib-res/COPYING-rfxgen
	cp $(RL_DIR)/ORIGEN.md $(B)/raylib-res/leeme.txt
	@touch $@

# D194: no es de la base: /apps/bin (la partición SAGUI-APPS) y /apps/raylib.
APPS_BINS += $(RL_BINS)
APPS_RECURSOS += raylib:$(B)/raylib-res
