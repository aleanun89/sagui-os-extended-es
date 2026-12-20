/* semaphore.h - semáforos POSIX sin nombre, con futex (D648).
 *
 * Parte de la libc común (userland/libc, D210). Entre hilos de un proceso; compartidos entre procesos, ENOSYS (no hay
 * memoria compartida). Los semáforos con nombre (sem_open) no existen. Funciones en pthread.c. */
#ifndef SAGUI_SEMAPHORE_H
#define SAGUI_SEMAPHORE_H
#include <time.h>
typedef struct { volatile unsigned int valor; } sem_t;
#define SEM_VALUE_MAX 0x7fffffff
int sem_init(sem_t *s, int compartido, unsigned valor);
int sem_destroy(sem_t *s);
int sem_post(sem_t *s);
int sem_wait(sem_t *s);
int sem_trywait(sem_t *s);
int sem_timedwait(sem_t *s, const struct timespec *limite);   /* CLOCK_REALTIME */
int sem_getvalue(sem_t *s, int *valor);
#endif
