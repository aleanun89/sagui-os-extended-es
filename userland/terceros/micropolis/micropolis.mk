# SPDX-License-Identifier: GPL-3.0-only
# micropolis.mk - cómo se compila /apps/bin/micropolis (D660): Micropolis, el simulador de ciudades de Will Wright
# (código libre de Electronic Arts, GPL-3.0 con los términos adicionales de la sección 7: sin marca «SimCity»), en el
# port a C puro del motor de MicropolisCore (userland/terceros/micropolis/fuentes/src/core, paridad bit a bit con el
# C++) y un cliente propio con la SDL 2 del sistema (fuentes/src/ui). Lo incluye el Makefile fuera de la variante sin
# GPL. MICROPOLIS=0 lo deja fuera.

MPL_DIR := userland/terceros/micropolis
MPL_S   := $(MPL_DIR)/fuentes
MPL_O   := $(B)/$(MPL_DIR)
MPL_SRC := $(wildcard $(MPL_S)/src/core/*.c) $(wildcard $(MPL_S)/src/ext/*.c) $(wildcard $(MPL_S)/src/ui/*.c) $(MPL_DIR)/plataforma/principal_micropolis.c
MPL_FLAGS := -m32 -march=i686 -std=gnu11 -O2 \
  -ffreestanding -fno-builtin -nostdlib -fno-pic -fno-pie \
  -fno-stack-protector -fno-asynchronous-unwind-tables \
  -ffunction-sections -fdata-sections -DNDEBUG \
  -mfpmath=387 -fexcess-precision=standard \
  -nostdinc -isystem $(shell $(CC) -print-file-name=include) \
  -Iuserland/libsdl2 -I$(MPL_S)/include -I$(LIBC_DIR) -Iuserland/inc -idirafter kernel/inc \
  -DSAGUI_MICROPOLIS -finput-charset=UTF-8 -fexec-charset=UTF-8 -Wall -Wno-unused-parameter
MPL_HDR := $(wildcard $(MPL_S)/include/*.h $(MPL_S)/include/*.inc $(MPL_S)/src/*/*.h) $(MPL_DIR)/micropolis.mk
MPL_OBJ := $(patsubst $(MPL_S)/%.c,$(MPL_O)/%.o,$(filter $(MPL_S)/%,$(MPL_SRC))) $(MPL_O)/principal_micropolis.o

include userland/libsdl2/sdl2_capas.mk

$(MPL_O)/src/%.o: $(MPL_S)/src/%.c $(MPL_HDR) $(LIBC_HDR) $(USER_HDR)
	@mkdir -p $(dir $@)
	env -u CPATH -u C_INCLUDE_PATH $(CC) $(MPL_FLAGS) -c -o $@ $<

$(MPL_O)/principal_micropolis.o: $(MPL_DIR)/plataforma/principal_micropolis.c $(MPL_HDR)
	@mkdir -p $(dir $@)
	env -u CPATH -u C_INCLUDE_PATH $(CC) $(MPL_FLAGS) -c -o $@ $<

# El texto del cliente va en UTF-8 (SDL_ttf lo espera así); el resto, como los demás ports con la SDL 2 (D230).
$(B)/userland/bin/micropolis: $(MPL_OBJ) $(SDL2_OBJ) $(B)/userland/libsdl2/sdl2_rwops.o $(SDL2CAPAS_OBJ) $(FONTES_OBJ) $(LIBC_OBJ) $(QJS_LIBM) $(LIBSAGUI_OBJ) userland/programa.ld
	@mkdir -p $(dir $@)
	$(LD) $(ULDFLAGS) -o $@.elf $(filter %.o,$^)
	objcopy --strip-all $@.elf $@
	@$(PY) $(CHECK_ELF32) $@.elf
APPS_BINS += $(B)/userland/bin/micropolis

# Los datos (GPL-3.0, de Electronic Arts): el atlas de tiles, los sprites, los ocho escenarios y las ciudades de ejemplo.
# D664: modulos.png (los módulos) se genera con tools/micropolis_modulos_arte.py; sus fuentes, las hojas grandes de
# datos/arte_mantenedor/ (unos 11 MB), se quedan en el repositorio y no entran en la imagen: solo se copian los PNG de datos/.
# D674: educacion.png (edificios de educación, aparcamiento, hoteles y central solar), de tools/micropolis_educacion_arte.py.
# D669: datos/musica/, seis MIDI de dominio público del Mutopia Project (82 KB) con su lista y sus créditos.
MPL_RECURSOS := $(B)/micropolis-res/.feito
$(MPL_RECURSOS): $(wildcard $(MPL_DIR)/datos/*.png $(MPL_DIR)/datos/escenarios/* $(MPL_DIR)/datos/ciudades/* $(MPL_DIR)/datos/musica/*) $(MPL_DIR)/COPYING $(MPL_DIR)/ORIGEM.md $(MPL_DIR)/LEEME.txt
	rm -rf $(B)/micropolis-res && mkdir -p $(B)/micropolis-res/escenarios $(B)/micropolis-res/ciudades $(B)/micropolis-res/musica
	cp $(MPL_DIR)/datos/*.png $(B)/micropolis-res/
	cp $(MPL_DIR)/datos/escenarios/* $(B)/micropolis-res/escenarios/
	cp $(MPL_DIR)/datos/ciudades/* $(B)/micropolis-res/ciudades/
	cp $(MPL_DIR)/datos/musica/* $(B)/micropolis-res/musica/
	cp $(MPL_DIR)/COPYING $(MPL_DIR)/ORIGEM.md $(MPL_DIR)/LEEME.txt $(B)/micropolis-res/
	@touch $@
APPS_RECURSOS += micropolis:$(B)/micropolis-res
