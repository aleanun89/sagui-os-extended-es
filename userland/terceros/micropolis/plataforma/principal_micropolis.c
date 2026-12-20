/* SPDX-License-Identifier: GPL-3.0-only */
/* principal_micropolis.c - el punto de entrada de SaguiOS (D660): los programas empiezan en
 * principal(argc, argv) (userland/libsagui/inicio.asm) y Micropolis, en C estándar, tiene main(). */
int main(int argc, char **argv);
int principal(int argc, char **argv) { return main(argc, argv); }
