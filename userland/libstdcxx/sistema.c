/* SPDX-License-Identifier: GPL-3.0-or-later */
/* sistema.c - lo que la libstdc++ (D671) pide al SaguiOS y no está en la libc común.
 *
 * La libsupc++ de GCC trae la personalidad, __cxa_throw, los guardas de los estáticos, operator new...
 * pero da por hechos de la libc: __cxa_atexit (los destructores de los objetos globales) y __dso_handle.
 * Y nuestro desenrollador (userland/libcxx/rt/desenrolar.c, compartido con el C++ mínimo) pide
 * cxxrt_aviso para el aviso de una línea antes de parar. Es lo mismo que hace el C++ mínimo
 * (userland/libcxx/rt/abi.cpp y cxxrt_sistema.c), en C y con un cerrojo: aquí hay hilos.
 */
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include "sagui.h"

void cxxrt_aviso(const char *texto)
{
    registrar("[CXX] %s", texto);
    fprintf(stderr, "%s\n", texto);
    fflush(stderr);
}

/* ---- destructores de los objetos globales y de los estáticos locales ---- */

void *__dso_handle = &__dso_handle;

struct ao_sair {
    void (*f)(void *);
    void *arg;
    struct ao_sair *prox;
};

static struct ao_sair *lista_ao_sair;
static int registrado;
static pthread_mutex_t cerrojo = PTHREAD_MUTEX_INITIALIZER;

/* En orden inverso al de registro (el último construido se destruye el primero). */
static void executar_ao_sair(void)
{
    for (;;) {
        pthread_mutex_lock(&cerrojo);
        struct ao_sair *a = lista_ao_sair;
        if (a) lista_ao_sair = a->prox;
        pthread_mutex_unlock(&cerrojo);
        if (!a) break;
        a->f(a->arg);
        free(a);
    }
}

int __cxa_atexit(void (*f)(void *), void *arg, void *dso)
{
    (void)dso;
    struct ao_sair *a = malloc(sizeof *a);
    if (!a) return -1;
    a->f = f;
    a->arg = arg;
    pthread_mutex_lock(&cerrojo);
    a->prox = lista_ao_sair;
    lista_ao_sair = a;
    int primero = !registrado;
    registrado = 1;
    pthread_mutex_unlock(&cerrojo);
    if (primero) atexit(executar_ao_sair);
    return 0;
}

void __cxa_finalize(void *dso)
{
    (void)dso;
    executar_ao_sair();
}

/* ---- la entrada ----
 * Los programas del SaguiOS empiezan en principal(argc, argv) (userland/libsagui/inicio.asm), que al
 * volver llama a sair sin pasar por exit(). Con la libstdc++ hay que salir por exit(): ahí se vacían
 * std::cout y los FILE, y corren los destructores de los globales (__cxa_atexit). Débil: un port que
 * necesita su propio lanzador (buscar datos, cambiar de carpeta) define principal y llama a main él. */
int main(int argc, char **argv);

__attribute__((weak)) int principal(int argc, char **argv)
{
    exit(main(argc, argv));
}

/* ---- ayudas de la libgcc ----
 * El anfitrión no trae la libgcc de 32 bits (D001): las que el g++ llama para enteros de 64 bits en
 * los programas C++ (std::countr_zero, std::popcount, __builtin_ffsll...) van aquí. Débiles. */
__attribute__((weak)) int __ffsdi2(long long x)
{
    unsigned long long v = (unsigned long long)x;
    if (!v) return 0;
    unsigned lo = (unsigned)v;
    if (lo) return __builtin_ctz(lo) + 1;
    return __builtin_ctz((unsigned)(v >> 32)) + 33;
}

__attribute__((weak)) int __popcountdi2(long long x)
{
    unsigned long long v = (unsigned long long)x;
    return __builtin_popcount((unsigned)v) + __builtin_popcount((unsigned)(v >> 32));
}
