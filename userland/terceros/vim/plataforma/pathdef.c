/* SPDX-License-Identifier: GPL-3.0-only */
/* pathdef.c - lo que el Makefile de Vim genera en auto/pathdef.c: dónde está $VIM y $VIMRUNTIME (D627).
 * En SaguiOS Vim vive en la partición de aplicaciones: /apps/bin/vim, /apps/vim/vimrc y /apps/vim/runtime. */
#include "vim.h"
char_u *default_vim_dir = (char_u *)"/apps/vim";
char_u *default_vimruntime_dir = (char_u *)"/apps/vim/runtime";
char_u *all_cflags = (char_u *)"gcc -m32 -Os (userland/terceros/vim/vim.mk)";
char_u *all_lflags = (char_u *)"ld -m elf_i386 (libc de SaguiOS)";
char_u *compiled_user = (char_u *)"SaguiOS";
char_u *compiled_sys = (char_u *)"saguios";
