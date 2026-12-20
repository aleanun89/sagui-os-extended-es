/* medir.c - cuánto tarda y cuánta memoria pide una orden (getrusage, D648).
 *   gcc -O2 -o medir medir.c && ./medir g++ -O2 -o holacpp hola.cpp */
#include <stdio.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    struct rusage u;
    int estado;
    if (argc < 2) { fprintf(stderr, "uso: medir ORDEN [ARGUMENTOS]\n"); return 2; }
    pid_t p = fork();
    if (p < 0) { perror("fork"); return 1; }
    if (p == 0) { execvp(argv[1], argv + 1); perror(argv[1]); _exit(127); }
    if (waitpid(p, &estado, 0) < 0 || getrusage(RUSAGE_CHILDREN, &u) != 0) { perror("medir"); return 1; }
    printf("medir: maximo de un proceso %ld KB, usuario %ld.%02ld s, sistema %ld.%02ld s, salida %d\n", u.ru_maxrss,
           (long)u.ru_utime.tv_sec, (long)u.ru_utime.tv_usec / 10000, (long)u.ru_stime.tv_sec,
           (long)u.ru_stime.tv_usec / 10000, WIFEXITED(estado) ? WEXITSTATUS(estado) : 128 + WTERMSIG(estado));
    return WIFEXITED(estado) ? WEXITSTATUS(estado) : 1;
}
