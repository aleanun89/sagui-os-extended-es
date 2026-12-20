/* sys/resource.h - uso de recursos, prioridades y límites (D210, D648).
 *
 * Parte de la libc común (userland/libc). Desde la D648 las cifras son las del kernel (SIS_USO): tiempo de CPU en el
 * programa y en el kernel (en tics de 10 ms), memoria máxima, fallos de página, disco y cambios de contexto; con los
 * hijos recogidos aparte. La estructura es la de Linux i386. Los campos que Linux también deja a cero
 * (ru_ixrss, ru_idrss, ru_isrss, ru_nswap, ru_msgsnd, ru_msgrcv, ru_nsignals) valen 0. */
#ifndef NS_SYS_RESOURCE_H
#define NS_SYS_RESOURCE_H

#include <sys/types.h>
#include <sys/time.h>
#define RUSAGE_SELF 0
#define RUSAGE_CHILDREN (-1)
#define RUSAGE_THREAD 1
struct rusage {
    struct timeval ru_utime, ru_stime;
    long ru_maxrss;                        /* KB */
    long ru_ixrss, ru_idrss, ru_isrss;
    long ru_minflt, ru_majflt, ru_nswap;
    long ru_inblock, ru_oublock;           /* bloques de 512 bytes */
    long ru_msgsnd, ru_msgrcv, ru_nsignals;
    long ru_nvcsw, ru_nivcsw;
};
/* Compatibilidad (D648): antes la estructura tenía solo los tres primeros campos (20 bytes). El símbolo
 * «getrusage» de la libc sigue escribiendo esos 20 bytes, para los programas dinámicos ya compilados; los nuevos
 * usan __getrusage_d648, que con una libc.so.1 anterior no existe: el cargador lo dice y no arranca, en vez de
 * escribir fuera de la estructura. */
#if defined(__GNUC__) || defined(__TINYC__)
int getrusage(int quem, struct rusage *r) __asm__("__getrusage_d648");
#else
#define getrusage __getrusage_d648
int getrusage(int quem, struct rusage *r);
#endif
#define PRIO_PROCESS 0
#define PRIO_PGRP    1
#define PRIO_USER    2
#define PRIO_MIN   (-20)
#define PRIO_MAX     20
int getpriority(int que, unsigned quem);
int setpriority(int que, unsigned quem, int prio);
/* D477: getrlimit/setrlimit (servidores.c). El único límite real es el de descriptores abiertos por proceso
 * (128, MAX_ARQUIVOS del kernel); setrlimit solo acepta lo que ya hay. */
typedef unsigned long rlim_t;
struct rlimit { rlim_t rlim_cur, rlim_max; };
#define RLIM_INFINITY (~0UL)
#define RLIMIT_CPU    0
#define RLIMIT_FSIZE  1
#define RLIMIT_DATA   2
#define RLIMIT_CORE   4
#define RLIMIT_RSS    5
#define RLIMIT_NPROC  6
#define RLIMIT_MEMLOCK 8
#define RLIMIT_STACK  3
#define RLIMIT_NOFILE 7
#define RLIMIT_AS     9
int getrlimit(int recurso, struct rlimit *l);
int setrlimit(int recurso, const struct rlimit *l);
#endif
