# SPDX-License-Identifier: GPL-3.0-or-later
# libstdcxx.mk - el C++ completo del SaguiOS (D671): la libstdc++ de GCC sobre la libc común.
#
# Convive con el C++ mínimo propio (userland/libcxx, D228): los ports de antes (OpenJazz, Vanilla Conquer,
# DOSBox, Cube, glmark2, Gearsystem, LaiNES...) siguen con él; lo nuevo (OpenRCT2, la prueba h671) usa este.
# Un mismo programa usa uno u otro, nunca los dos (tienen sus propios __cxa_* y operator new).
#
# Las fuentes son las de GCC 13.3.0 (la versión del g++ del anfitrión), fuera de git: las baja
# tools/libstdcxx_fuentes.sh en userland/terceros/libstdcxx/fuentes. Sin ellas (o sin g++), STDCXX_OK
# queda vacío y lo que necesita este C++ no se compila; el resto del sistema, igual.
#
# Cómo se construye: el configure y los Makefile de la propia libstdc++ (las listas de ficheros y las
# opciones de cada carpeta son las suyas), en $(B)/stdcxx/obra, con userland/libstdcxx/compilador.sh como
# compilador (el gcc del anfitrión en 32 bits, la libc común en -isystem y enlaces de prueba de verdad
# contra la libc). Las excepciones usan nuestro desenrollador (userland/libcxx/rt/desenrolar.c) con la
# personalidad y el __cxa_* de la libsupc++. Lo que la libstdc++ pide al sistema y no está en la libc
# (__cxa_atexit, el aviso de una línea) va en userland/libstdcxx/sistema.c.
#
# El configure se revisa: el config.h que produce se compara con userland/libstdcxx/config.h.referencia
# y, si cambia (otra libc, otro compilador), la construcción para y dice qué cambió. Así un cambio en la
# libc no cambia en silencio lo que la libstdc++ cree que hay.
#
# Para usarlo, un programa compila con $(CXXFLAGS_STDCXX) y enlaza con $(ULDFLAGS_CXX) y $(STDCXX_ENLACE)
# (en ese orden, detrás de sus objetos).

STDCXX_VER   := 13.3.0
STDCXX_DIR   := userland/libstdcxx
STDCXX_FONTE := userland/terceros/libstdcxx/fuentes/gcc-$(STDCXX_VER)
# Fuera de la variante sin GPL (SEM_GPL=1): la libstdc++ es GPL-3.0 (con la excepción de GCC).
STDCXX_OK    := $(if $(and $(filter 1,$(CXX_OK)),$(filter-out 1,$(SEM_GPL)),$(wildcard userland/terceros/libstdcxx/fuentes/.preparado)),1)
STDCXX_B     := $(B)/stdcxx
STDCXX_OBRA  := $(STDCXX_B)/obra
STDCXX_FEITO := $(STDCXX_B)/.feito
STDCXX_A     := $(STDCXX_OBRA)/src/.libs/libstdc++.a
STDCXX_SIS   := $(STDCXX_B)/sistema.o

# Las opciones de la libstdc++ misma: -O2 como el upstream, secciones por función (--gc-sections deja
# solo lo usado) y la x87 (D076: la libm de doble precisión es la variante x87).
STDCXX_OPC := -O2 -ffunction-sections -fdata-sections

# Las de quien la usa. Sin -ffreestanding (en GCC 13 la libstdc++ se vuelve «freestanding» con él y
# quita iostream, thread, filesystem...) y sin -nostdinc++ de la mínima: las cabeceras son las de
# $(STDCXX_OBRA)/include, que el make de la libstdc++ arma con las fuentes y su c++config.h.
CXXFLAGS_STDCXX := -m32 -march=i686 -std=gnu++20 -O2 \
  -fno-pic -fno-pie -fno-stack-protector -ffunction-sections -fdata-sections \
  -mfpmath=387 -fexcess-precision=standard \
  -nostdinc -nostdinc++ \
  -I$(STDCXX_OBRA)/include/i686-pc-elf -I$(STDCXX_OBRA)/include -I$(STDCXX_FONTE)/libstdc++-v3/libsupc++ \
  -isystem $(CXXRT_ENVOLT) -isystem $(LIBC_DIR) -isystem $(STDCXX_DIR)/inc \
  -isystem $(shell $(CC) -print-file-name=include) -idirafter userland/inc -idirafter kernel/inc \
  -U__linux__ -U__linux -Ulinux -U__gnu_linux__ -U__unix__ -U__unix -Uunix -D__SAGUIOS__ -DSAGUI_LIBC_COMPLETA

# El resto de la libc de C99 (userland/libc/completa/): fuera de LIBC_OBJ a propósito. Los ports de C con configure
# (FFmpeg...) prueban si existe, p. ej., ldexpf enlazando contra la libc; si la encontraran, dejarían de usar la suya
# y les faltaría la declaración (que solo se ve con SAGUI_LIBC_COMPLETA). Así, para ellos la libc es la de siempre.
STDCXX_LIBC := $(patsubst %.c,$(B)/%.o,$(wildcard $(LIBC_DIR)/completa/*.c))

# Lo que se enlaza detrás del programa: la libstdc++ (lleva la libsupc++ dentro), nuestro desenrollador,
# lo del sistema, el resto de la libc de C99 y la libc común con su libm y la libsagui.
STDCXX_ENLACE := $(STDCXX_A) $(B)/$(CXXRT_DIR)/rt/desenrolar.o $(STDCXX_SIS) $(STDCXX_LIBC) $(LIBC_OBJ) $(QJS_LIBM) $(LIBSAGUI_OBJ)

ifeq ($(STDCXX_OK),1)

# Las opciones del configure (D671):
#   --build = --host = i686-pc-elf: «nativo» (con enlaces de prueba de verdad, ver compilador.sh);
#   --disable-tls: el SaguiOS no tiene TLS (__thread): los globales de las excepciones van por pthread_key;
#   --disable-cet: sin CET (es i686);
#   los hilos: el modelo lo dice «g++ -v» (posix): std::thread, mutex, condition_variable... sobre
#   userland/libc/pthread.c, con gthr-posix.h (el $(STDCXX_B)/libgcc/gthr-default.h que lo elige es nuestro);
#   --enable-libstdcxx-time=yes: steady_clock con clock_gettime(CLOCK_MONOTONIC), sleep_for con nanosleep
#   y this_thread::yield con sched_yield (sin él, el configure no los busca);
#   --enable-clocale=generic: el «locale» C de siempre (no hay newlocale/uselocale);
#   --disable-wchar_t: la libc no tiene <wchar.h> (std::wstring y los flujos anchos no están);
#   --disable-libstdcxx-verbose: el terminate por defecto no imprime (ahorra el demangler en cada programa);
#   --disable-libstdcxx-pch, --disable-nls, --disable-shared, --disable-multilib, --disable-symvers:
#   solo la biblioteca estática, sin precompilados ni traducciones.
#   --disable-libstdcxx-backtrace: sin std::stacktrace (pide libbacktrace);
#   --with-libstdcxx-zoneinfo=no: sin la base de husos horarios de C++20 (std::chrono::tzdb).
# Y tres valores que el configure «nativo» calcularía ejecutando un programa (EOF, SEEK_CUR, SEEK_END de
# userland/libc/stdio.h): se le dan hechos (STDCXX_CACHE). Además, que no use pthread_rwlock_t: el de la
# libc es un mutex (un segundo lector del mismo hilo se bloquearía); sin él, std::shared_mutex usa el suyo,
# con un mutex y dos condition_variable. Y que no use openat: el de la libc no entiende la carpeta (abre la ruta
# tal cual); con openat, dirfd y unlinkat la libstdc++ recorre las carpetas solo por el nombre (std::filesystem::
# remove_all) y abría «sub» desde la carpeta actual. Sin él, usa la ruta entera y unlinkat con el dirfd (que sí va).
STDCXX_CONFIGURE := --build=i686-pc-elf --host=i686-pc-elf --target=i686-pc-elf \
  --disable-tls --disable-cet --enable-libstdcxx-time=yes --enable-clocale=generic --disable-wchar_t \
  --disable-libstdcxx-verbose --disable-libstdcxx-pch --disable-nls --disable-shared --enable-static \
  --disable-multilib --disable-symvers --disable-libstdcxx-backtrace --without-libiconv-prefix \
  --with-libstdcxx-zoneinfo=no
STDCXX_CACHE := glibcxx_cv_stdio_eof=-1 glibcxx_cv_stdio_seek_cur=1 glibcxx_cv_stdio_seek_end=2 \
  ac_cv_type_pthread_rwlock_t=no glibcxx_cv_openat=no

# Los objetos con los que el configure prueba los enlaces (rutas absolutas: el configure corre en obra/).
# Con sistema.o: su principal() llama al main() de las pruebas del configure. Solo se reescribe si cambia la
# lista: recompilar un .c de la libc no rehace el configure ni la libstdc++ (diez minutos); cambiar una
# cabecera de la libc sí (lo que la libstdc++ cree que hay sale de las declaraciones, y lo vigila config.h).
$(STDCXX_B)/enlace.lst: $(LIBC_OBJ) $(QJS_LIBM) $(LIBSAGUI_OBJ) $(STDCXX_SIS) $(STDCXX_LIBC) $(STDCXX_DIR)/libstdcxx.mk
	@mkdir -p $(dir $@)
	@rm -f $@.tmp
	@$(foreach o,$(abspath $(STDCXX_SIS) $(STDCXX_LIBC) $(LIBC_OBJ) $(QJS_LIBM) $(LIBSAGUI_OBJ)),echo $(o) >> $@.tmp;)
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

STDCXX_AMBIENTE := SAGUI_RAIZ=$(abspath .) SAGUI_ENVOLT=$(abspath $(CXXRT_ENVOLT)) SAGUI_ENLACE=$(abspath $(STDCXX_B)/enlace.lst)

# El configure (una vez; si cambia la libc o este .mk, se rehace desde cero).
$(STDCXX_OBRA)/config.status: $(STDCXX_B)/enlace.lst $(STDCXX_DIR)/compilador.sh $(LIBC_HDR) \
    $(wildcard $(STDCXX_DIR)/inc/*.h) $(CXXRT_ENVOLT)/.feito userland/terceros/libstdcxx/fuentes/.preparado
	rm -rf $(STDCXX_OBRA) && mkdir -p $(STDCXX_OBRA) $(STDCXX_B)/libgcc
	printf '/* D671: los hilos de la libstdc++ van sobre pthread (gthr-posix.h). */\n#include "gthr-posix.h"\n' > $(STDCXX_B)/libgcc/gthr-default.h
	cd $(STDCXX_OBRA) && env -u CPATH -u C_INCLUDE_PATH -u CPLUS_INCLUDE_PATH -u LIBRARY_PATH $(STDCXX_AMBIENTE) \
	  CC="$(abspath $(STDCXX_DIR)/compilador.sh) c" CXX="$(abspath $(STDCXX_DIR)/compilador.sh) c++" \
	  CFLAGS="$(STDCXX_OPC)" CXXFLAGS="$(STDCXX_OPC)" \
	  $(abspath $(STDCXX_FONTE))/libstdc++-v3/configure $(STDCXX_CONFIGURE) $(STDCXX_CACHE) > configure.log 2>&1 \
	  || { tail -30 configure.log; exit 1; }
	@if ! diff -u $(STDCXX_DIR)/config.h.referencia $(STDCXX_OBRA)/config.h > $(STDCXX_B)/config.h.diff; then \
	  cat $(STDCXX_B)/config.h.diff; \
	  echo "libstdcxx.mk: el config.h de la libstdc++ ha cambiado (arriba). Revíselo y, si es bueno,"; \
	  echo "  cp $(STDCXX_OBRA)/config.h $(STDCXX_DIR)/config.h.referencia"; \
	  rm -f $@; exit 1; fi

# La biblioteca: cabeceras, libsupc++ y src con los Makefile de la libstdc++.
$(STDCXX_FEITO): $(STDCXX_OBRA)/config.status
	env -u CPATH -u C_INCLUDE_PATH -u CPLUS_INCLUDE_PATH -u LIBRARY_PATH -u MAKEFLAGS -u MFLAGS $(STDCXX_AMBIENTE) \
	  $(MAKE) -C $(STDCXX_OBRA) -j2 all-recursive > $(STDCXX_B)/make.log 2>&1 \
	  || { grep -B2 -A12 -m3 "rror" $(STDCXX_B)/make.log; exit 1; }
	@touch $@

$(STDCXX_A): $(STDCXX_FEITO)

$(STDCXX_SIS): $(STDCXX_DIR)/sistema.c $(LIBC_HDR) $(USER_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_CFLAGS) -Wall -Wextra -Iuserland/inc -idirafter kernel/inc -c -o $@ $<

# La prueba del C++20 completo (h671): /apps/testes/cxx20.
STDCXX_TESTES_BIN := $(B)/userland/testes-cxx/cxx20
$(B)/userland/testes-cxx/cxx20.o: tests/cxx20_completo.cpp $(STDCXX_FEITO)
	@mkdir -p $(dir $@)
	env -u CPATH -u CPLUS_INCLUDE_PATH $(CXX) $(CXXFLAGS_STDCXX) -Wall -Wextra -c -o $@ $<

$(STDCXX_TESTES_BIN): $(B)/userland/testes-cxx/cxx20.o $(STDCXX_ENLACE) userland/programa_cxx.ld
	@mkdir -p $(dir $@)
	$(LD) $(ULDFLAGS_CXX) -o $@.elf $(filter %.o %.a,$^)
	objcopy --strip-all $@.elf $@
	@$(PY) $(CHECK_ELF32) $@.elf
else
STDCXX_TESTES_BIN :=
endif
