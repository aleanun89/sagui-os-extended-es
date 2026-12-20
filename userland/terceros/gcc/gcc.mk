# SPDX-License-Identifier: GPL-3.0-or-later
# gcc.mk - GCC dentro del SaguiOS (D647): las binutils 2.42, GCC 13.3.0 (C y C++), patch y pkg-config que corren
# en el propio SaguiOS, en la partición de aplicaciones (/apps), no en el ramdisk.
#
# Las fuentes no van en git: tools/gcc_fuentes.sh las baja a userland/terceros/gcc/fuentes. Sin ellas, sin la
# libstdc++ de la D671 (STDCXX_OK; GCC está escrito en C++) o con GCC_DENTRO=0, no se construye nada.
# Fuera de SEM_GPL=1 (GPL-3.0; STDCXX_OK ya lo excluye).
#
# Cómo se construyen: con sus propios configure y Makefile, en cruzado (build = el PC, host = target =
# i686-pc-linux-gnu, ver abajo) y con userland/terceros/gcc/cruzado.sh como compilador: el gcc/g++ del PC en 32 bits
# con la libc común y la libstdc++ de la D671 que enlaza ejecutables de verdad del SaguiOS. Los programas que GCC
# ejecuta mientras se construye (genattrtab...) los compila userland/terceros/gcc/anfitriao.sh, el del PC.
#
# El triplete es i686-pc-linux-gnu A PROPÓSITO: el SaguiOS compila sus programas con el gcc de Linux en 32 bits
# (D001), así que el ABI que ya usan la libc común y la libstdc++ (int32_t = int, el «mangling» de C++, las
# excepciones) es exactamente el de ese objetivo. Lo que es del SaguiOS (sin __linux__, sus cabeceras, crt1.o,
# programa_cxx.ld, enlace estático, la libc común) va en su fichero «specs» (userland/terceros/gcc/sagui/specs).
# Con host = target, GCC se cree nativo: busca as y ld junto a él y en el PATH, sin prefijos.
#
# El --prefix es /apps, como un /usr: gcc y g++ en /apps/bin, cc1 en /apps/libexec/gcc, la libgcc y las cabeceras
# de GCC en /apps/lib/gcc, las de C++ en /apps/include/c++. Así el gcc de /apps/bin encuentra lo suyo (GCC calcula
# las rutas desde donde está su ejecutable: con --prefix=/apps/gcc y el ejecutable en /apps/bin buscaba en
# /apps/libexec). Lo demás, en /apps/gcc: sagui/ (cabeceras de la libc, programa.ld), ejemplos, léeme, licencias.

GCC_DENTRO ?= 1
GCCD_DIR := userland/terceros/gcc
GCCD_F   := $(GCCD_DIR)/fuentes
GCCD_OK  := $(if $(and $(filter 1,$(STDCXX_OK)),$(filter 1,$(GCC_DENTRO)),$(wildcard $(GCCD_F)/.preparado)),1)

ifeq ($(GCCD_OK),1)
GCCD_B      := $(B)/gcc-dentro
GCCD_TRIPLE := i686-pc-linux-gnu
GCCD_PREFIJO := /apps
GCCD_BINU   := binutils-2.42
GCCD_VER    := 13.3.0

# La libc del SaguiOS en un .a para lo cruzado: así el enlace solo coge lo que hace falta (con los objetos
# sueltos entraría todo, y la zlib.o de la libc chocaría con la zlib propia de las binutils y de GCC).
# inicio.asm.o (el _inicio) y sistema.o (el principal() que llama a main y sale por exit, D671) van aparte.
GCCD_LIBC_OBJ := $(filter-out %/inicio.asm.o,$(LIBC_OBJ) $(QJS_LIBM) $(LIBSAGUI_OBJ)) $(STDCXX_LIBC) $(B)/$(CXXRT_DIR)/rt/desenrolar.o
GCCD_LIBC_A   := $(GCCD_B)/libsagui-c.a
$(GCCD_LIBC_A): $(GCCD_LIBC_OBJ)
	@mkdir -p $(dir $@)
	@rm -f $@ && ar rcs $@ $^

# Lo que las binutils y GCC piden al sistema y no está en la libc (plataforma/sagui_gcc.h, que cruzado.sh incluye
# delante de todo): va aparte, para que la libc de los demás ports no cambie.
GCCD_COMPAT := $(GCCD_B)/compat.o
$(GCCD_COMPAT): $(GCCD_DIR)/plataforma/compat.c $(GCCD_DIR)/plataforma/sagui_gcc.h $(LIBC_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_CFLAGS) -Wall -Wextra -include $(GCCD_DIR)/plataforma/sagui_gcc.h -c -o $@ $<

# Solo se reescribe si cambia la lista (como el enlace.lst de la libstdc++): recompilar un .c de la libc no
# rehace los configure.
$(GCCD_B)/enlace.lst: $(GCCD_LIBC_A) $(GCCD_COMPAT) $(STDCXX_SIS) $(STDCXX_A) $(B)/userland/libsagui/inicio.asm.o $(GCCD_DIR)/gcc.mk
	@mkdir -p $(dir $@)
	@rm -f $@.tmp
	@$(foreach o,$(abspath $(B)/userland/libsagui/inicio.asm.o $(STDCXX_SIS) $(GCCD_COMPAT) $(STDCXX_A) $(GCCD_LIBC_A)),echo $(o) >> $@.tmp;)
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

# Sin TLS (__thread): el SaguiOS no prepara %gs por hilo (D671). bfd y GCC lo usarían si el configure lo ve
# (enlaza bien, pero cae al ejecutar). Van en el ambiente para que los configure de cada carpeta los vean.
GCCD_CACHE := ac_cv_tls=none gcc_cv_have_tls=no ac_cv_c_bigendian=no
GCCD_AMBIENTE := env -u CPATH -u C_INCLUDE_PATH -u CPLUS_INCLUDE_PATH -u LIBRARY_PATH -u MAKEFLAGS -u MFLAGS \
  SAGUI_RAIZ=$(abspath .) SAGUI_ENVOLT=$(abspath $(CXXRT_ENVOLT)) SAGUI_STDCXX=$(abspath $(STDCXX_OBRA)) \
  SAGUI_ENLACE=$(abspath $(GCCD_B)/enlace.lst) $(GCCD_CACHE)
GCCD_CRUZADO := CC="$(abspath $(GCCD_DIR)/cruzado.sh) c" CXX="$(abspath $(GCCD_DIR)/cruzado.sh) c++" \
  AR=ar RANLIB=ranlib NM=nm STRIP=strip OBJDUMP=objdump READELF=readelf \
  CC_FOR_BUILD="$(abspath $(GCCD_DIR)/anfitriao.sh) c" CXX_FOR_BUILD="$(abspath $(GCCD_DIR)/anfitriao.sh) c++" \
  CFLAGS="-O2" CXXFLAGS="-O2" CFLAGS_FOR_BUILD="-O2" CXXFLAGS_FOR_BUILD="-O2" MAKEINFO=true
GCCD_HOST := --build=x86_64-pc-linux-gnu --host=$(GCCD_TRIPLE) --target=$(GCCD_TRIPLE) --prefix=$(GCCD_PREFIJO) \
  --disable-nls --disable-werror --disable-shared --enable-static

# ---- fase 1: las binutils (as, ld, ar, nm, objdump, readelf, strip, size, addr2line...) ----
# Sin gdb, gold, gprof(ng), complementos (plugins: dlopen), debuginfod, zstd ni CTF. El host de las binutils es
# i686-pc-elf y no el de Linux: con host = target = Linux, bfd lee los «core» de Linux (trad-core.c, <sys/user.h>),
# que el SaguiOS no tiene. Lo que hacen (el objetivo, elf_i386, -z separate-code por defecto como el ld del PC)
# no cambia: eso lo decide el target. bfd exige TLS para su error (bfd.c, «static TLS»); sin TLS en el
# SaguiOS va vacío (-DTLS=): las binutils son de un solo hilo.
GCCD_BINU_O := $(GCCD_B)/binutils
$(GCCD_BINU_O)/config.status: $(GCCD_B)/enlace.lst $(GCCD_DIR)/cruzado.sh $(GCCD_DIR)/plataforma/sagui_gcc.h $(wildcard $(GCCD_DIR)/plataforma/include/*.h $(GCCD_DIR)/plataforma/antes/*.h) $(LIBC_HDR) $(CXXRT_ENVOLT)/.feito
	rm -rf $(GCCD_BINU_O) && mkdir -p $(GCCD_BINU_O)
	cd $(GCCD_BINU_O) && $(GCCD_AMBIENTE) $(GCCD_CRUZADO) CFLAGS="-O2 -DTLS=" $(abspath $(GCCD_F)/$(GCCD_BINU))/configure $(subst --host=$(GCCD_TRIPLE),--host=i686-pc-elf,$(GCCD_HOST)) \
	  --disable-gdb --disable-gdbserver --disable-sim --disable-gold --disable-gprof --disable-gprofng \
	  --disable-plugins --disable-libctf --without-debuginfod --without-zstd --without-msgpack \
	  --enable-ld=default > configure.log 2>&1 || { tail -30 configure.log; exit 1; }

GCCD_BINU_FEITO := $(GCCD_BINU_O)/.feito
$(GCCD_BINU_FEITO): $(GCCD_BINU_O)/config.status
	cd $(GCCD_BINU_O) && $(GCCD_AMBIENTE) $(MAKE) -j2 MAKEINFO=true all-binutils all-gas all-ld > make.log 2>&1 \
	  || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	@touch $@

# Los ejecutables de /apps/bin, sin símbolos. as y ld salen de gas/as-new y ld/ld-new; c++filt, de cxxfilt.
GCCD_BINU_PROGS := as:gas/as-new ld:ld/ld-new ar:binutils/ar ranlib:binutils/ranlib nm:binutils/nm-new \
  objdump:binutils/objdump objcopy:binutils/objcopy readelf:binutils/readelf strip:binutils/strip-new \
  size:binutils/size addr2line:binutils/addr2line strings:binutils/strings c++filt:binutils/cxxfilt
GCCD_BIN := $(GCCD_B)/bin
GCCD_BINU_BINS := $(foreach p,$(GCCD_BINU_PROGS),$(GCCD_BIN)/$(firstword $(subst :, ,$(p))))
# Las reglas de varios ejecutables son agrupadas (`&:`): con `make -j6` una regla normal de varios objetivos se
# ejecuta una vez por objetivo a la vez y las copias chocan («chmod: cannot access c++filt»).
# Reenlazar si cambia la libc común (o la libstdc++): los configure dependen solo de enlace.lst (la lista), para que
# cambiar un .c de la libc no los rehaga; los ejecutables se borran y make los vuelve a enlazar.
GCCD_REENLACE := $(GCCD_LIBC_A) $(GCCD_COMPAT) $(STDCXX_A) $(STDCXX_SIS)
$(GCCD_BINU_O)/.enlazado: $(GCCD_BINU_FEITO) $(GCCD_REENLACE)
	cd $(GCCD_BINU_O) && rm -f $(foreach p,$(GCCD_BINU_PROGS),$(lastword $(subst :, ,$(p)))) \
	  && $(GCCD_AMBIENTE) $(MAKE) -j2 MAKEINFO=true all-binutils all-gas all-ld >> make.log 2>&1 \
	  || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	@touch $@
$(GCCD_BINU_BINS) &: $(GCCD_BINU_O)/.enlazado
	@mkdir -p $(GCCD_BIN)
	@$(foreach p,$(GCCD_BINU_PROGS),objcopy --strip-all $(GCCD_BINU_O)/$(lastword $(subst :, ,$(p))) $(GCCD_BIN)/$(firstword $(subst :, ,$(p))) &&) chmod 755 $(GCCD_BIN)/*
	@$(foreach p,$(GCCD_BINU_PROGS),$(PY) $(CHECK_ELF32) $(GCCD_BINU_O)/$(lastword $(subst :, ,$(p))) &&) true
APPS_BINS += $(GCCD_BINU_BINS)

# ---- fase 2 y 3: GCC 13.3.0 (gcc, g++, cpp, cc1, cc1plus, collect2) ----
# Primero lo que cc1 necesita para correr, en el SaguiOS: GMP (en C genérico, sin ensamblador), MPFR y MPC,
# estáticas, en $(GCCD_B)/prereq. GMP solo usa m4 para su ensamblador; sin él (--disable-assembly), M4=false
# le basta al configure (y si algo lo llamara, fallaría a la vista).
GCCD_PRE := $(GCCD_B)/prereq
GCCD_PRE_HOST := --build=x86_64-pc-linux-gnu --host=i686-pc-elf --prefix=$(abspath $(GCCD_PRE)) --disable-shared --enable-static
$(GCCD_PRE)/.gmp: $(GCCD_B)/enlace.lst $(GCCD_DIR)/cruzado.sh
	rm -rf $(GCCD_B)/gmp && mkdir -p $(GCCD_B)/gmp
	cd $(GCCD_B)/gmp && $(GCCD_AMBIENTE) $(GCCD_CRUZADO) ABI=32 M4=false $(abspath $(GCCD_F))/gmp-6.2.1/configure $(GCCD_PRE_HOST) \
	  --disable-assembly --disable-cxx > configure.log 2>&1 || { tail -30 configure.log; exit 1; }
	cd $(GCCD_B)/gmp && $(GCCD_AMBIENTE) $(MAKE) -j2 > make.log 2>&1 && $(GCCD_AMBIENTE) $(MAKE) install >> make.log 2>&1 \
	  || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	@touch $@
$(GCCD_PRE)/.mpfr: $(GCCD_PRE)/.gmp
	rm -rf $(GCCD_B)/mpfr && mkdir -p $(GCCD_B)/mpfr
	cd $(GCCD_B)/mpfr && $(GCCD_AMBIENTE) $(GCCD_CRUZADO) $(abspath $(GCCD_F))/mpfr-4.1.0/configure $(GCCD_PRE_HOST) \
	  --with-gmp=$(abspath $(GCCD_PRE)) --disable-thread-safe > configure.log 2>&1 || { tail -30 configure.log; exit 1; }
	cd $(GCCD_B)/mpfr && $(GCCD_AMBIENTE) $(MAKE) -j2 > make.log 2>&1 && $(GCCD_AMBIENTE) $(MAKE) install >> make.log 2>&1 \
	  || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	@touch $@
$(GCCD_PRE)/.mpc: $(GCCD_PRE)/.mpfr
	rm -rf $(GCCD_B)/mpc && mkdir -p $(GCCD_B)/mpc
	cd $(GCCD_B)/mpc && $(GCCD_AMBIENTE) $(GCCD_CRUZADO) $(abspath $(GCCD_F))/mpc-1.2.1/configure $(GCCD_PRE_HOST) \
	  --with-gmp=$(abspath $(GCCD_PRE)) --with-mpfr=$(abspath $(GCCD_PRE)) > configure.log 2>&1 || { tail -30 configure.log; exit 1; }
	cd $(GCCD_B)/mpc && $(GCCD_AMBIENTE) $(MAKE) -j2 > make.log 2>&1 && $(GCCD_AMBIENTE) $(MAKE) install >> make.log 2>&1 \
	  || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	@touch $@

# GCC: host = target = i686-pc-linux-gnu (ver arriba), --prefix=/apps, solo C y C++, sin bootstrap (no se
# puede: el compilador nuevo no corre en el PC), sin LTO, complementos, isl ni zstd. Las cabeceras del sistema
# (--with-native-system-header-dir) son las de la libc común en /apps/gcc/sagui/include, aunque el «specs» las pone
# él mismo con -nostdinc. El configure prueba qué sabe el ensamblador del objetivo con las binutils del PC en 32
# bits (objetivo.sh: las mismas 2.42 que van dentro). Se construye solo «all-gcc» (el compilador; las bibliotecas
# del objetivo, la libgcc, aparte). Sin las autopruebas: ejecutan el cc1 recién hecho, que es del SaguiOS (se quitan
# de SELFTEST_TARGETS en el gcc/Makefile que genera su configure; la orden de make no llega: el Makefile de arriba
# no pasa las variables de la línea de órdenes).
GCCD_GCC_O := $(GCCD_B)/gcc
GCCD_OBJ_HERR := $(GCCD_B)/objetivo
GCCD_GCC_CACHE := gcc_cv_as=$(abspath $(GCCD_OBJ_HERR))/as gcc_cv_ld=$(abspath $(GCCD_OBJ_HERR))/ld \
  gcc_cv_nm=$(abspath $(GCCD_OBJ_HERR))/nm gcc_cv_objdump=$(abspath $(GCCD_OBJ_HERR))/objdump \
  gcc_cv_readelf=$(abspath $(GCCD_OBJ_HERR))/readelf
$(GCCD_GCC_O)/config.status: $(GCCD_PRE)/.mpc $(GCCD_B)/enlace.lst $(GCCD_DIR)/cruzado.sh $(GCCD_DIR)/objetivo.sh \
    $(GCCD_DIR)/plataforma/sagui_gcc.h $(wildcard $(GCCD_DIR)/plataforma/include/*.h $(GCCD_DIR)/plataforma/antes/*.h) $(LIBC_HDR) $(STDCXX_FEITO)
	rm -rf $(GCCD_GCC_O) $(GCCD_OBJ_HERR) && mkdir -p $(GCCD_GCC_O) $(GCCD_OBJ_HERR)
	@for h in as ld nm objdump readelf; do printf '#!/bin/sh\nexec %s %s "$$@"\n' $(abspath $(GCCD_DIR)/objetivo.sh) $$h \
	  > $(GCCD_OBJ_HERR)/$$h && chmod +x $(GCCD_OBJ_HERR)/$$h; done
	cd $(GCCD_GCC_O) && $(GCCD_AMBIENTE) $(GCCD_GCC_CACHE) $(GCCD_CRUZADO) \
	  AS_FOR_TARGET=$(abspath $(GCCD_OBJ_HERR))/as LD_FOR_TARGET=$(abspath $(GCCD_OBJ_HERR))/ld \
	  NM_FOR_TARGET=$(abspath $(GCCD_OBJ_HERR))/nm OBJDUMP_FOR_TARGET=$(abspath $(GCCD_OBJ_HERR))/objdump \
	  READELF_FOR_TARGET=$(abspath $(GCCD_OBJ_HERR))/readelf \
	  $(abspath $(GCCD_F))/gcc-$(GCCD_VER)/configure $(GCCD_HOST) \
	  --enable-languages=c,c++ --disable-bootstrap --disable-multilib --disable-lto --disable-plugin \
	  --without-isl --without-zstd --disable-libsanitizer --disable-libgomp --disable-libquadmath \
	  --disable-libssp --disable-libvtv --disable-libitm --disable-libatomic --disable-libstdcxx-pch \
	  --disable-host-shared --disable-default-pie --disable-default-ssp --disable-tls \
	  --with-arch=i686 --with-tune=generic --with-gmp=$(abspath $(GCCD_PRE)) --with-mpfr=$(abspath $(GCCD_PRE)) \
	  --with-mpc=$(abspath $(GCCD_PRE)) --with-local-prefix=$(GCCD_PREFIJO)/gcc/local \
	  --with-native-system-header-dir=$(GCCD_PREFIJO)/gcc/sagui/include --with-pkgversion=GCC \
	  > configure.log 2>&1 || { tail -30 configure.log; exit 1; }

GCCD_GCC_FEITO := $(GCCD_GCC_O)/.feito
$(GCCD_GCC_FEITO): $(GCCD_GCC_O)/config.status
	cd $(GCCD_GCC_O) && $(GCCD_AMBIENTE) $(MAKE) -j2 MAKEINFO=true configure-gcc > make.log 2>&1 \
	  || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	sed -i 's/^SELFTEST_TARGETS = .*/SELFTEST_TARGETS =/' $(GCCD_GCC_O)/gcc/Makefile
	mkdir -p $(GCCD_GCC_O)/gcc/d   # genhooks escribe ahí los ganchos de D aunque D no se construya
	@# El Makefile de gcc (cruzado de host distinto) hace «$(GCCD_TRIPLE)-gcc -dumpspecs» para su fichero specs, que
	@# no se usa (va el nuestro, sagui/specs): basta el gcc del PC en 32 bits.
	@# (En una carpeta propia: con objetivo/ en el PATH, el «ld» del PC se buscaría a sí mismo sin fin.)
	mkdir -p $(GCCD_B)/objetivo-gcc && printf '#!/bin/sh\nexec gcc -m32 "$$@"\n' > $(GCCD_B)/objetivo-gcc/$(GCCD_TRIPLE)-gcc \
	  && chmod +x $(GCCD_B)/objetivo-gcc/$(GCCD_TRIPLE)-gcc
	cd $(GCCD_GCC_O) && $(GCCD_AMBIENTE) PATH="$(abspath $(GCCD_B)/objetivo-gcc):$$PATH" $(MAKE) -j2 MAKEINFO=true all-gcc >> make.log 2>&1 \
	  || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	@touch $@

# La libgcc.a de los programas que se compilen dentro (divisiones de 64 bits, __builtin_* sin instrucción, los
# __float128 por software, __cpu_model...). Con el configure de la libgcc (el de arriba, «configure-target-libgcc»)
# y el gcc del PC en 32 bits como compilador del objetivo (objetivo.sh cc, con las cabeceras del GCC recién hecho).
# Solo libgcc.a: sin el desenrollador de GCC (sin bibliotecas compartidas, la libgcc lo metería en libgcc.a; los
# programas de C++ usan el nuestro, D671): LIB2ADDEH se queda solo con emutls.c, el TLS emulado con el que este
# GCC (sin TLS) compila thread_local. Ni crtbegin/crtend (programa.ld ya lleva los constructores, mejora 094).
GCCD_LIBGCC_O := $(GCCD_GCC_O)/$(GCCD_TRIPLE)/libgcc
GCCD_LIBGCC_A := $(GCCD_LIBGCC_O)/libgcc.a
$(GCCD_LIBGCC_A): $(GCCD_GCC_FEITO) $(GCCD_DIR)/objetivo.sh
	rm -rf $(GCCD_LIBGCC_O)
	@printf '#!/bin/sh\nexec %s cc "$$@"\n' $(abspath $(GCCD_DIR)/objetivo.sh) > $(GCCD_OBJ_HERR)/cc && chmod +x $(GCCD_OBJ_HERR)/cc
	cd $(GCCD_GCC_O) && $(GCCD_AMBIENTE) SAGUI_GCC_INC=$(abspath $(GCCD_GCC_O))/gcc/include $(MAKE) \
	  CC_FOR_TARGET=$(abspath $(GCCD_OBJ_HERR))/cc GCC_FOR_TARGET=$(abspath $(GCCD_OBJ_HERR))/cc \
	  AR_FOR_TARGET=ar RANLIB_FOR_TARGET=ranlib NM_FOR_TARGET=nm \
	  AS_FOR_TARGET=$(abspath $(GCCD_OBJ_HERR))/as LD_FOR_TARGET=$(abspath $(GCCD_OBJ_HERR))/ld \
	  configure-target-libgcc > libgcc.log 2>&1 || { tail -30 libgcc.log; exit 1; }
	@# Sin la pila partida (-fsplit-stack: t-stack, generic-morestack.c usa <sys/syscall.h> de Linux): en el SaguiOS
	@# no hay. Se quita de la lista de fragmentos del Makefile que genera el configure de la libgcc.
	sed -i 's| $$(srcdir)/config/t-stack $$(srcdir)/config/i386/t-stack-i386||' $(GCCD_LIBGCC_O)/Makefile
	cd $(GCCD_LIBGCC_O) && $(GCCD_AMBIENTE) SAGUI_GCC_INC=$(abspath $(GCCD_GCC_O))/gcc/include \
	  $(MAKE) -j2 libgcc.a LIB2ADDEH='$$(srcdir)/emutls.c' >> ../../libgcc.log 2>&1 || { grep -B3 -A12 -m3 "rror" ../../libgcc.log; exit 1; }

# Los ejecutables de GCC: gcc, g++ y cpp a /apps/bin; cc1, cc1plus y collect2 a /apps/libexec/gcc (donde los busca
# el gcc, por el --prefix). Las cabeceras propias de GCC (stddef.h, stdarg.h, cpuid.h, x86intrin.h...) a
# /apps/lib/gcc/$(GCCD_TRIPLE)/13.3.0/include.
GCCD_GCC_BINS := $(GCCD_BIN)/gcc $(GCCD_BIN)/g++ $(GCCD_BIN)/cpp
# Detrás de la libgcc (solo orden): su configure vuelve a pasar por «all-gcc» y, con `make -j`, los dos a la vez en la
# misma carpeta se pisan (tmp-macro_list, D648).
$(GCCD_GCC_O)/.enlazado: $(GCCD_GCC_FEITO) $(GCCD_REENLACE) | $(GCCD_LIBGCC_A)
	cd $(GCCD_GCC_O)/gcc && rm -f xgcc xg++ cpp cc1 cc1plus collect2
	cd $(GCCD_GCC_O) && $(GCCD_AMBIENTE) PATH="$(abspath $(GCCD_B)/objetivo-gcc):$$PATH" $(MAKE) -j2 MAKEINFO=true all-gcc >> make.log 2>&1 \
	  || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	@touch $@
$(GCCD_GCC_BINS) &: $(GCCD_GCC_O)/.enlazado
	@mkdir -p $(GCCD_BIN)
	objcopy --strip-all $(GCCD_GCC_O)/gcc/xgcc $(GCCD_BIN)/gcc
	objcopy --strip-all $(GCCD_GCC_O)/gcc/xg++ $(GCCD_BIN)/g++
	objcopy --strip-all $(GCCD_GCC_O)/gcc/cpp $(GCCD_BIN)/cpp
	chmod 755 $(GCCD_GCC_BINS)
APPS_BINS += $(GCCD_GCC_BINS)

# libstdc++ para g++ (fase 3): las cabeceras instaladas por sus Makefile (con las de la libsupc++) y la biblioteca.
GCCD_CXX_INST := $(GCCD_B)/cxx-inst
$(GCCD_CXX_INST)/.feito: $(STDCXX_FEITO)
	rm -rf $(GCCD_CXX_INST)
	env -u MAKEFLAGS -u MFLAGS $(MAKE) -C $(STDCXX_OBRA)/include install DESTDIR=$(abspath $(GCCD_CXX_INST)) > /dev/null
	env -u MAKEFLAGS -u MFLAGS $(MAKE) -C $(STDCXX_OBRA)/libsupc++ install-stdHEADERS install-bitsHEADERS \
	  DESTDIR=$(abspath $(GCCD_CXX_INST)) > /dev/null
	@touch $@

# ---- fase 4: GNU patch y pkg-config (pkgconf) ----
# patch trae gnulib, que no conoce la libc común: se le dice que getprogname existe (compat.c) y está declarada
# (plataforma/declaraciones.h, con -include solo al compilar, no en el configure) y el tipo de getgroups.
GCCD_DECL := CFLAGS="-O2 -include $(abspath $(GCCD_DIR)/plataforma/declaraciones.h)"
GCCD_PATCH_CACHE := ac_cv_func_getprogname=yes ac_cv_have_decl_getprogname=yes ac_cv_type_getgroups=gid_t
# pkgconf busca los .pc en /apps/lib/pkgconfig (y en PKG_CONFIG_PATH).
$(GCCD_B)/patch/.feito: $(GCCD_DIR)/plataforma/declaraciones.h $(GCCD_B)/enlace.lst $(GCCD_DIR)/cruzado.sh $(GCCD_DIR)/plataforma/sagui_gcc.h
	rm -rf $(GCCD_B)/patch && mkdir -p $(GCCD_B)/patch
	cd $(GCCD_B)/patch && $(GCCD_AMBIENTE) $(GCCD_PATCH_CACHE) $(GCCD_CRUZADO) $(abspath $(GCCD_F))/patch-2.7.6/configure \
	  --build=x86_64-pc-linux-gnu --host=i686-pc-elf --prefix=/apps --disable-nls --disable-xattr \
	  > configure.log 2>&1 || { tail -30 configure.log; exit 1; }
	cd $(GCCD_B)/patch && $(GCCD_AMBIENTE) $(MAKE) -j2 $(GCCD_DECL) > make.log 2>&1 || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	@touch $@
$(GCCD_B)/pkgconf/.feito: $(GCCD_B)/enlace.lst $(GCCD_DIR)/cruzado.sh $(GCCD_DIR)/plataforma/sagui_gcc.h
	rm -rf $(GCCD_B)/pkgconf && mkdir -p $(GCCD_B)/pkgconf
	cd $(GCCD_B)/pkgconf && $(GCCD_AMBIENTE) $(GCCD_CRUZADO) $(abspath $(GCCD_F))/pkgconf-2.1.1/configure \
	  --build=x86_64-pc-linux-gnu --host=i686-pc-elf --prefix=/apps --disable-shared --enable-static \
	  --with-pkg-config-dir=/apps/lib/pkgconfig --with-system-libdir=/apps/lib \
	  --with-system-includedir=/apps/gcc/sagui/include > configure.log 2>&1 || { tail -30 configure.log; exit 1; }
	cd $(GCCD_B)/pkgconf && $(GCCD_AMBIENTE) $(MAKE) -j2 $(GCCD_DECL) > make.log 2>&1 || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	@touch $@
$(GCCD_B)/patch/.enlazado: $(GCCD_B)/patch/.feito $(GCCD_REENLACE)
	cd $(GCCD_B)/patch && rm -f src/patch && $(GCCD_AMBIENTE) $(MAKE) -j2 $(GCCD_DECL) >> make.log 2>&1 \
	  || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	@touch $@
$(GCCD_B)/pkgconf/.enlazado: $(GCCD_B)/pkgconf/.feito $(GCCD_REENLACE)
	cd $(GCCD_B)/pkgconf && rm -f pkgconf && $(GCCD_AMBIENTE) $(MAKE) -j2 $(GCCD_DECL) >> make.log 2>&1 \
	  || { grep -B3 -A12 -m3 "rror" make.log; exit 1; }
	@touch $@
$(GCCD_BIN)/patch: $(GCCD_B)/patch/.enlazado
	@mkdir -p $(dir $@)
	objcopy --strip-all $(GCCD_B)/patch/src/patch $@ && chmod 755 $@
	@$(PY) $(CHECK_ELF32) $(GCCD_B)/patch/src/patch
$(GCCD_BIN)/pkg-config: $(GCCD_B)/pkgconf/.enlazado
	@mkdir -p $(dir $@)
	objcopy --strip-all $(GCCD_B)/pkgconf/pkgconf $@ && chmod 755 $@
	@$(PY) $(CHECK_ELF32) $(GCCD_B)/pkgconf/pkgconf
APPS_BINS += $(GCCD_BIN)/patch $(GCCD_BIN)/pkg-config

# ---- fase 5: CMake 3.28.3 (D648) ----
# Lo configura el cmake del PC (3.24 o más nuevo, por --fresh; sin él, se queda fuera) con cmake/cruzado.cmake. Solo
# el programa cmake, con GNU make (que ya va dentro): sin ctest, cpack, ccmake, interfaz gráfica, depurador ni
# OpenSSL. Las fuentes no se tocan:
#   cmake/proyecto_sagui.cmake  cambia la libcurl y la nghttp2 que trae por cmake/sin_curl.c (file(DOWNLOAD) falla
#                               diciendo por qué) y reenlaza cuando cambia la libc común (SAGUI_REENLACE)
#   cmake/libuv_sagui.cmake     añade a la libuv sus ficheros «posix» y cmake/libuv_sagui.c
# La <uv/posix.h> con -include en todo: unix.h solo la incluye en los sistemas que conoce, y el tamaño de uv_loop_t
# tiene que ser el mismo en la libuv y en el C++ de CMake. CMAKE_DENTRO=0 lo quita.
CMAKE_DENTRO ?= 1
GCCD_CMAKE_PC := $(shell command -v cmake 2>/dev/null)
ifeq ($(CMAKE_DENTRO),1)
ifneq ($(and $(GCCD_CMAKE_PC),$(wildcard $(GCCD_F)/cmake-3.28.3/CMakeLists.txt)),)
GCCD_CM   := $(abspath $(GCCD_F))/cmake-3.28.3
GCCD_CM_O := $(GCCD_B)/cmake
GCCD_CM_D := $(abspath $(GCCD_DIR))/cmake
GCCD_CM_FLAGS := -include $(GCCD_CM)/Utilities/cmlibuv/include/uv/posix.h
GCCD_VAZIO :=
GCCD_CM_REENLACE := $(subst $(GCCD_VAZIO) $(GCCD_VAZIO),;,$(strip $(abspath $(GCCD_REENLACE))))
$(GCCD_CM_O)/obra/.configurado: $(GCCD_B)/enlace.lst $(GCCD_DIR)/cruzado.sh $(GCCD_DIR)/plataforma/sagui_gcc.h \
    $(wildcard $(GCCD_DIR)/cmake/*.cmake) $(GCCD_DIR)/cmake/Platform/SaguiOS.cmake $(LIBC_HDR) $(CXXRT_ENVOLT)/.feito $(STDCXX_FEITO)
	mkdir -p $(GCCD_CM_O)/obra
	printf '#!/bin/sh\nexec %s c "$$@"\n' $(abspath $(GCCD_DIR)/cruzado.sh) > $(GCCD_CM_O)/cc
	printf '#!/bin/sh\nexec %s c++ "$$@"\n' $(abspath $(GCCD_DIR)/cruzado.sh) > $(GCCD_CM_O)/c++
	chmod +x $(GCCD_CM_O)/cc $(GCCD_CM_O)/c++
	cd $(GCCD_CM_O)/obra && $(GCCD_AMBIENTE) $(GCCD_CMAKE_PC) --fresh -G "Unix Makefiles" -S $(GCCD_CM) -B . \
	  -DCMAKE_TOOLCHAIN_FILE=$(GCCD_CM_D)/cruzado.cmake \
	  -DSAGUI_CRUZADO_CC=$(abspath $(GCCD_CM_O))/cc -DSAGUI_CRUZADO_CXX=$(abspath $(GCCD_CM_O))/c++ \
	  "-DCMAKE_TRY_COMPILE_PLATFORM_VARIABLES=SAGUI_CRUZADO_CC;SAGUI_CRUZADO_CXX" \
	  "-DSAGUI_REENLACE=$(GCCD_CM_REENLACE)" \
	  -DCMAKE_PROJECT_CMake_INCLUDE=$(GCCD_CM_D)/proyecto_sagui.cmake \
	  -DCMAKE_PROJECT_libuv_INCLUDE=$(GCCD_CM_D)/libuv_sagui.cmake \
	  -DCMAKE_BUILD_TYPE=Release "-DCMAKE_C_FLAGS_RELEASE=-O2 -DNDEBUG" "-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG" \
	  "-DCMAKE_C_FLAGS=$(GCCD_CM_FLAGS)" "-DCMAKE_CXX_FLAGS=$(GCCD_CM_FLAGS)" \
	  -DCMAKE_INSTALL_PREFIX=/apps -DCMAKE_USE_SYSTEM_LIBRARIES=OFF -DCMAKE_USE_OPENSSL=OFF -DBUILD_TESTING=OFF \
	  -DBUILD_CursesDialog=OFF -DBUILD_QtDialog=OFF -DCMake_ENABLE_DEBUGGER=OFF \
	  > ../configure.log 2>&1 || { tail -30 ../configure.log; exit 1; }
	@touch $@
$(GCCD_CM_O)/.enlazado: $(GCCD_CM_O)/obra/.configurado $(GCCD_REENLACE) $(wildcard $(GCCD_DIR)/cmake/*.c)
	cd $(GCCD_CM_O)/obra && $(GCCD_AMBIENTE) $(MAKE) -j2 cmake > ../make.log 2>&1 \
	  || { grep -B3 -A12 -m3 "rror" ../make.log; exit 1; }
	@touch $@
$(GCCD_BIN)/cmake: $(GCCD_CM_O)/.enlazado
	@mkdir -p $(dir $@)
	objcopy --strip-all $(GCCD_CM_O)/obra/bin/cmake $@ && chmod 755 $@
	@$(PY) $(CHECK_ELF32) $(GCCD_CM_O)/obra/bin/cmake
APPS_BINS += $(GCCD_BIN)/cmake

# /apps/share/cmake-3.28: los módulos y plantillas de CMake (los busca desde donde está su ejecutable), con la
# plataforma SaguiOS y las licencias de CMake y de las bibliotecas que lleva dentro.
GCCD_CM_DATOS := $(GCCD_CM_O)/share
$(GCCD_CM_DATOS)/.feito: $(GCCD_CM_O)/obra/.configurado $(wildcard $(GCCD_DIR)/cmake/Platform/*.cmake)
	mkdir -p $(GCCD_CM_DATOS)/licencias
	cp -r $(GCCD_CM)/Modules $(GCCD_CM)/Templates $(GCCD_CM_DATOS)/
	cp $(GCCD_DIR)/cmake/Platform/*.cmake $(GCCD_CM_DATOS)/Modules/Platform/
	cp $(GCCD_CM)/Copyright.txt $(GCCD_CM_DATOS)/licencias/cmake.txt
	for l in libuv:LICENSE libarchive:COPYING expat:COPYING jsoncpp:LICENSE librhash:COPYING bzip2:LICENSE zstd:LICENSE \
	  liblzma:COPYING; do cp $(GCCD_CM)/Utilities/cm$${l%%:*}/$${l#*:} $(GCCD_CM_DATOS)/licencias/$${l%%:*}.txt || exit 1; done
	head -30 $(GCCD_CM)/Utilities/cmzlib/zlib.h > $(GCCD_CM_DATOS)/licencias/zlib.txt
	@touch $@
APPS_RECURSOS += share/cmake-3.28:$(GCCD_CM_DATOS)
APPS_RECURSOS_DEP += $(GCCD_CM_DATOS)/.feito
endif
endif

# ---- /apps/gcc, /apps/lib/gcc, /apps/libexec/gcc e /apps/include/c++: GCC y lo que necesitan sus programas ----
#   sagui/programa.ld            el guion de enlace (programa_cxx.ld: con .eh_frame, para que C++ lance excepciones)
#   sagui/include                las cabeceras de la libc común; sagui/ y kernel/ (las de la libsagui), cxx/ (los
#                                envoltorios «extern "C"» de C++, D228)
#   lib/gcc/$(GCCD_TRIPLE)/13.3.0  crt1.o (el _inicio de la libsagui), libc.a (la libc común entera, con el C99
#                                completo de la D671, su libm, la libsagui y el principal() que llama a main),
#                                libm.a y libpthread.a vacías (todo está en libc.a; así -lm y -lpthread valen)
#   ejemplos/, leeme.txt, las licencias
GCCD_RAIZ  := $(GCCD_B)/raiz
GCCD_LIBD  := $(GCCD_RAIZ)/lib/gcc/$(GCCD_TRIPLE)/$(GCCD_VER)
GCCD_APP   := $(GCCD_RAIZ)/gcc
GCCD_KERNEL_H := kernel/inc/abi.h kernel/inc/fuso.h kernel/inc/sha256.h kernel/inc/tipos.h kernel/inc/esquemas.h
$(GCCD_RAIZ)/.feito: $(GCCD_GCC_O)/.enlazado $(GCCD_LIBGCC_A) $(GCCD_CXX_INST)/.feito $(GCCD_DIR)/sagui/specs $(STDCXX_A) \
    $(GCCD_LIBC_OBJ) $(STDCXX_SIS) $(B)/userland/libsagui/inicio.asm.o $(LIBC_HDR) $(USER_HDR) \
    $(CXXRT_ENVOLT)/.feito userland/programa_cxx.ld $(wildcard $(GCCD_DIR)/ejemplos/* $(GCCD_DIR)/ejemplos/*/*) $(GCCD_DIR)/leeme.txt $(GCCD_DIR)/gcc.mk
	rm -rf $(GCCD_RAIZ) && mkdir -p $(GCCD_APP)/sagui/include/sagui $(GCCD_APP)/sagui/include/kernel $(GCCD_LIBD) \
	  $(GCCD_APP)/ejemplos $(GCCD_APP)/licencias
	cp userland/programa_cxx.ld $(GCCD_APP)/sagui/programa.ld
	cp -r $(LIBC_DIR)/*.h $(LIBC_DIR)/arpa $(LIBC_DIR)/netinet $(LIBC_DIR)/sys $(GCCD_APP)/sagui/include/
	cp userland/libstdcxx/inc/stdint.h $(GCCD_APP)/sagui/include/
	cp userland/inc/*.h $(GCCD_APP)/sagui/include/sagui/
	cp $(GCCD_KERNEL_H) $(GCCD_APP)/sagui/include/kernel/
	cp -r $(CXXRT_ENVOLT) $(GCCD_APP)/sagui/include/cxx && rm -f $(GCCD_APP)/sagui/include/cxx/.feito
	objcopy --rename-section .text.inicio=.text,alloc,code,readonly,load,contents \
	  --add-symbol _start=.text:0,global,function $(B)/userland/libsagui/inicio.asm.o $(GCCD_LIBD)/crt1.o
	ar rcs $(GCCD_LIBD)/libc.a $(GCCD_LIBC_OBJ) $(STDCXX_SIS)
	ar rc $(GCCD_LIBD)/libm.a && ar rc $(GCCD_LIBD)/libpthread.a
	@# GCC: cc1, cc1plus, collect2, sus cabeceras, la libgcc, el specs del SaguiOS (sagui/specs)
	mkdir -p $(GCCD_RAIZ)/libexec/gcc/$(GCCD_TRIPLE)/$(GCCD_VER)
	for p in cc1 cc1plus collect2; do objcopy --strip-all $(GCCD_GCC_O)/gcc/$$p $(GCCD_RAIZ)/libexec/gcc/$(GCCD_TRIPLE)/$(GCCD_VER)/$$p \
	  && chmod 755 $(GCCD_RAIZ)/libexec/gcc/$(GCCD_TRIPLE)/$(GCCD_VER)/$$p || exit 1; done
	cp -rL $(GCCD_GCC_O)/gcc/include $(GCCD_LIBD)/include
	objcopy --strip-debug $(GCCD_LIBGCC_A) $(GCCD_LIBD)/libgcc.a
	cp $(GCCD_DIR)/sagui/specs $(GCCD_LIBD)/specs
	@# C++: la libstdc++ de la D671 (C++20 completo) y sus cabeceras; el c++config.h de i686-pc-elf va a la carpeta
	@# del triplete de este GCC (es la misma configuración: la libstdc++ se compiló con el g++ de Linux en 32 bits).
	cp $(STDCXX_A) $(GCCD_LIBD)/libstdc++.a && ar rc $(GCCD_LIBD)/libsupc++.a
	mkdir -p $(GCCD_RAIZ)/include && cp -r $(GCCD_CXX_INST)/usr/local/include/c++ $(GCCD_RAIZ)/include/
	mv $(GCCD_RAIZ)/include/c++/$(GCCD_VER)/i686-pc-elf $(GCCD_RAIZ)/include/c++/$(GCCD_VER)/$(GCCD_TRIPLE)
	cp -r $(GCCD_DIR)/ejemplos/* $(GCCD_APP)/ejemplos/
	cp $(GCCD_DIR)/leeme.txt $(GCCD_APP)/leeme.txt
	cp $(GCCD_F)/$(GCCD_BINU)/COPYING3 $(GCCD_APP)/licencias/COPYING3
	cp $(GCCD_F)/gcc-$(GCCD_VER)/COPYING.RUNTIME $(GCCD_APP)/licencias/COPYING.RUNTIME
	cp $(GCCD_F)/gmp-6.2.1/COPYING.LESSERv3 $(GCCD_APP)/licencias/COPYING.LESSERv3
	@touch $@
APPS_RECURSOS += gcc:$(GCCD_APP) lib/gcc:$(GCCD_RAIZ)/lib/gcc libexec:$(GCCD_RAIZ)/libexec include:$(GCCD_RAIZ)/include
APPS_RECURSOS_DEP += $(GCCD_RAIZ)/.feito
endif
