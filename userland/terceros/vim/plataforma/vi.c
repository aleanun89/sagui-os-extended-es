/* SPDX-License-Identifier: GPL-3.0-only */
/* vi.c - la orden `vi` (D627): ejecuta /apps/bin/vim con los mismos argumentos. Es el mismo Vim (no el modo
 * compatible con vi: eso se pide con `vi -C` o `:set compatible`); mkimagem no admite enlaces simbolicos en /apps. */
#include <unistd.h>
#include <stdio.h>

int principal(int argc, char **argv)
{
    (void)argc;
    argv[0] = "vim";
    execv("/apps/bin/vim", argv);
    fprintf(stderr, "vi: no he podido ejecutar /apps/bin/vim\n");
    return 127;
}
