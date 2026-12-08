// SPDX-License-Identifier: GPL-3.0-only
/* principal_herramienta.c - el punto de entrada de las herramientas hechas con raylib (rFXGen...) en SaguiOS (D639).
 * A diferencia de los ejemplos (principal_raylib.c, que entran en /apps/raylib para leer sus recursos), una herramienta guarda
 * y abre los ficheros del usuario: entra en su carpeta personal ($HOME; sin ella, la raíz) y llama al main() de la herramienta. */
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv);

int principal(int argc, char **argv)
{
    const char *casa = getenv("HOME");
    if (!casa || chdir(casa) != 0)
        (void)chdir("/");
    return main(argc, argv);
}
