// SPDX-License-Identifier: GPL-3.0-only
/* principal_raylib.c - el punto de entrada de los ejemplos de raylib en SaguiOS (D639).
 * Los programas de SaguiOS empiezan en principal(argc, argv) (userland/libsagui/inicio.asm): este fichero se coloca en
 * /apps/raylib (donde están los recursos que cargan los ejemplos con rutas relativas, «resources/...») y llama al
 * main() del ejemplo, que no se toca. */
#include <unistd.h>

int main(void);

int principal(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (chdir("/apps/raylib") != 0)
        (void)chdir("/");
    return main();
}
