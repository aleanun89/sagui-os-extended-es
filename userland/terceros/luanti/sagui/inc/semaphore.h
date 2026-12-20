/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* semaphore.h de Luanti en SaguiOS (D675): la libc común no tiene semáforos POSIX. Los sin nombre, sobre un mutex y una
 * variable de condición (pthread, D458), que es lo que usa src/threading/semaphore.cpp. */
#ifndef SAGUI_LUANTI_SEMAPHORE_H
#define SAGUI_LUANTI_SEMAPHORE_H
#include <errno.h>
#include <pthread.h>
#include <time.h>
typedef struct { pthread_mutex_t m; pthread_cond_t c; unsigned n; } sem_t;
static inline int sem_init(sem_t *s, int compartido, unsigned valor)
{
	if (compartido) { errno = ENOSYS; return -1; }
	pthread_mutex_init(&s->m, 0); pthread_cond_init(&s->c, 0); s->n = valor;
	return 0;
}
static inline int sem_destroy(sem_t *s) { pthread_cond_destroy(&s->c); pthread_mutex_destroy(&s->m); return 0; }
static inline int sem_post(sem_t *s)
{
	pthread_mutex_lock(&s->m); s->n++; pthread_cond_signal(&s->c); pthread_mutex_unlock(&s->m);
	return 0;
}
static inline int sem_wait(sem_t *s)
{
	pthread_mutex_lock(&s->m);
	while (!s->n) pthread_cond_wait(&s->c, &s->m);
	s->n--;
	pthread_mutex_unlock(&s->m);
	return 0;
}
static inline int sem_trywait(sem_t *s)
{
	int hay;
	pthread_mutex_lock(&s->m);
	hay = s->n != 0;
	if (hay) s->n--;
	pthread_mutex_unlock(&s->m);
	if (!hay) { errno = EAGAIN; return -1; }
	return 0;
}
static inline int sem_timedwait(sem_t *s, const struct timespec *limite)
{
	int r = 0;
	pthread_mutex_lock(&s->m);
	while (!s->n && r != ETIMEDOUT) r = pthread_cond_timedwait(&s->c, &s->m, limite);
	if (s->n) { s->n--; r = 0; }
	pthread_mutex_unlock(&s->m);
	if (r) { errno = r; return -1; }
	return 0;
}
#endif
