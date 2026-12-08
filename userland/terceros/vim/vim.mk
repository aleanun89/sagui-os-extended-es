# SPDX-License-Identifier: GPL-3.0-only
# vim.mk - Vim 9.1.2148 dentro de SaguiOS: /apps/bin/vim (D627, docs/vim.md). Lo incluye el Makefile.
#
# Vim (licencia Vim; los cambios de SaguiOS, GPL-3.0, y la cláusula II.2.e de la licencia permite distribuir el
# Vim modificado bajo la GPL v2 o posterior: docs/terceros.md) viene de tools/vim_fuentes.sh (no va en git). Se
# compila con gcc contra la libc común, con la config.h de plataforma/auto/ escrita a mano (sin ./configure): solo
# terminal, sin GUI ni X, sin intérpretes externos, sin biblioteca de termcap (usa sus «termcaps» incorporados:
# xterm, ansi...). Los dobles van con la x87 (QJS_LIBM), como el resto de los ports. Sin fuentes se salta con un
# aviso. VIM_DENTRO=0 lo desactiva.

VIM_DIR := userland/terceros/vim
VIM_F   := $(VIM_DIR)/fuentes
VIM_DENTRO ?= 1

ifeq ($(VIM_DENTRO),1)
ifneq ($(wildcard $(VIM_F)/.preparado),)
VIM_NOM := alloc arabic arglist autocmd beval buffer change blob blowfish cindent clientserver clipboard cmdexpand cmdhist \
  crypt crypt_zip debugger dict diff digraph drawline drawscreen edit eval evalbuffer evalfunc evalvars evalwindow ex_cmds \
  ex_cmds2 ex_docmd ex_eval ex_getln fileio filepath findfile float fold fuzzy getchar gc gui_xim hardcopy hashtab help \
  highlight if_cscope if_xcmdsrv indent insexpand linematch list locale logfile map mark match mbyte memline menu misc1 \
  misc2 mouse move normal ops option optionstr os_unix popupmenu popupwin profiler pty quickfix regexp register screen \
  scriptfile search session sha256 sign sound spell spellfile spellsuggest strings syntax tabpanel tag term terminal testing \
  textformat textobject textprop time tuple typval ui undo usercmd userfunc version vim9class vim9cmds vim9compile \
  vim9execute vim9expr vim9generics vim9instr vim9script vim9type viminfo window bufwrite charset json main memfile message
VIM_SRC := $(addprefix $(VIM_F)/src/,$(addsuffix .c,$(VIM_NOM))) $(addprefix $(VIM_F)/src/xdiff/,xdiffi.c xemit.c xprepare.c xutils.c xhistogram.c xpatience.c) \
  $(VIM_DIR)/plataforma/pathdef.c $(VIM_DIR)/plataforma/compat.c $(VIM_DIR)/plataforma/principal_main.c
VIM_OBJ := $(patsubst %.c,$(B)/%.o,$(VIM_SRC))
VIM_HDR := $(wildcard $(VIM_F)/src/*.h $(VIM_F)/src/xdiff/*.h $(VIM_F)/src/proto/*.pro $(VIM_DIR)/plataforma/*.h $(VIM_DIR)/plataforma/auto/*.h)

VIM_FLAGS := $(filter-out -mgeneral-regs-only -Wall -Wextra,$(UCFLAGS)) -mfpmath=387 -fexcess-precision=standard \
  -Os -w -fcommon -nostdinc -isystem $(shell $(CC) -print-file-name=include) -I$(LIBC_DIR) \
  -I$(VIM_DIR)/plataforma -I$(VIM_F)/src -I$(VIM_F)/src/proto -I$(VIM_F)/src/xdiff -DHAVE_CONFIG_H -DUNIX -D_GNU_SOURCE \
  -fexec-charset=UTF-8 \
  -DMODIFIED_BY='"SaguiOS-Extended"'

$(VIM_OBJ): $(B)/%.o: %.c $(VIM_HDR) $(LIBC_HDR) $(VIM_DIR)/vim.mk
	@mkdir -p $(dir $@)
	$(CC) $(VIM_FLAGS) -c -o $@ $<

$(B)/userland/bin/vim: $(VIM_OBJ) $(LIBC_OBJ) $(QJS_LIBM) $(LIBSAGUI_OBJ) userland/programa.ld
	@mkdir -p $(dir $@)
	$(LD) $(ULDFLAGS) -o $@.elf $(filter %.o,$^)
	objcopy --strip-all $@.elf $@
	@$(PY) $(CHECK_ELF32) $@.elf

# `vi`: un envoltorio mínimo que hace exec de /apps/bin/vim (sin enlaces simbólicos en /apps)
$(B)/userland/bin/vi: $(B)/$(VIM_DIR)/plataforma/vi.o $(LIBC_OBJ) $(QJS_LIBM) $(LIBSAGUI_OBJ) userland/programa.ld
	@mkdir -p $(dir $@)
	$(LD) $(ULDFLAGS) -o $@.elf $(filter %.o,$^)
	objcopy --strip-all $@.elf $@
	@$(PY) $(CHECK_ELF32) $@.elf
$(B)/$(VIM_DIR)/plataforma/vi.o: $(VIM_DIR)/plataforma/vi.c $(LIBC_HDR) $(VIM_DIR)/vim.mk
	@mkdir -p $(dir $@)
	$(CC) $(VIM_FLAGS) -c -o $@ $<

# /apps/vim: el runtime reducido, el vimrc de sistema, el léeme y la licencia (el árbol de /apps lo arma APPS_RECURSOS)
VIM_RAIZ := $(B)/vim-raiz
VIM_RUNTIME := $(shell find $(VIM_F)/runtime -type f 2>/dev/null)
$(VIM_RAIZ)/.feito: $(VIM_RUNTIME) $(VIM_DIR)/vimrc $(VIM_DIR)/leeme.txt $(VIM_F)/LICENSE $(VIM_DIR)/vim.mk
	rm -rf $(VIM_RAIZ) && mkdir -p $(VIM_RAIZ)
	cp -r $(VIM_F)/runtime $(VIM_RAIZ)/runtime
	cp $(VIM_DIR)/vimrc $(VIM_RAIZ)/vimrc
	cp $(VIM_DIR)/leeme.txt $(VIM_RAIZ)/leeme.txt
	cp $(VIM_F)/LICENSE $(VIM_RAIZ)/LICENCIA-VIM.txt
	@touch $@
APPS_RECURSOS += vim:$(VIM_RAIZ)
$(B)/apps/.feito: $(VIM_RAIZ)/.feito

# D194: no es de la base: /apps/bin (la partición SAGUI-APPS), que está en el PATH.
APPS_BINS += $(B)/userland/bin/vim $(B)/userland/bin/vi
else
$(info Makefile: sin fuentes de Vim: se salta vim de dentro (tools/vim_fuentes.sh, docs/vim.md))
endif
endif
