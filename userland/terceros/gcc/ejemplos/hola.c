/* hola.c - el primer programa en C, compilado con gcc dentro del SaguiOS (D647).
 *   gcc -O2 -o hola hola.c && ./hola */
#include <stdio.h>
#include <string.h>

static unsigned long factorial(unsigned n)
{
    return n < 2 ? 1 : n * factorial(n - 1);
}

int main(int argc, char **argv)
{
    printf("Hola desde gcc dentro del SaguiOS (%d argumentos)\n", argc);
    for (int i = 1; i < argc; i++)
        printf("  argumento %d: %s (%u letras)\n", i, argv[i], (unsigned)strlen(argv[i]));
    printf("10! = %lu\n", factorial(10));
    return 0;
}
