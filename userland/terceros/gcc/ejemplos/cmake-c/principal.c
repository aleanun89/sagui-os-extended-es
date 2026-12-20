#include <math.h>
#include <stdio.h>
#include "config.h"
#include "cuentas.h"

int main(void)
{
    int bien = 1;
#ifndef TIENE_POPCOUNT
    bien = 0;
#endif
#ifdef TIENE_DISPARATE
    bien = 0;
#endif
#ifndef TIENE_SOCKETPAIR
    bien = 0;
#endif
#ifdef TIENE_INVENTADA
    bien = 0;
#endif
    printf("Hola desde un proyecto de C hecho con CMake en %s (%d bits)\n", SISTEMA, BYTES_PUNTERO * 8);
    printf("10! = %ld, raiz de 2 = %.4f, preguntas al compilador: %s\n", factorial(10), sqrt(2.0), bien ? "bien" : "MAL");
    return bien ? 0 : 1;
}
