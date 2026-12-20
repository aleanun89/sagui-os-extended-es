// SPDX-License-Identifier: GPL-3.0-or-later
/* sqlite_cerrojos.cpp - los cerrojos de SQLite con pthread (D675).
 *
 * SQLite solo trae cerrojos para Unix y Windows; en un sistema propio (SQLITE_OS_OTHER) deja unos vacíos salvo que el programa
 * dé los suyos con sqlite3_config(SQLITE_CONFIG_MUTEX), que es lo que se hace aquí. Luanti abre el mapa, los jugadores y las
 * cuentas en el hilo del servidor y lee el mapa también desde los que lo generan. */
#include "lancador.h"
#include "sqlite3.h"
#include <pthread.h>

struct sqlite3_mutex { pthread_mutex_t m; };

namespace {
constexpr int N_FIXOS = 16;   // SQLITE_MUTEX_STATIC_MAIN (2) .. STATIC_VFS3 (13)
sqlite3_mutex fixos[N_FIXOS];

int iniciar()
{
	static bool feito;
	if (!feito)
		for (auto &f : fixos) pthread_mutex_init(&f.m, nullptr);
	feito = true;
	return SQLITE_OK;
}
int terminar() { return SQLITE_OK; }

sqlite3_mutex *criar(int tipo)
{
	if (tipo != SQLITE_MUTEX_FAST && tipo != SQLITE_MUTEX_RECURSIVE)
		return tipo < N_FIXOS ? &fixos[tipo] : nullptr;
	auto *p = new sqlite3_mutex;
	pthread_mutexattr_t a;
	pthread_mutexattr_init(&a);
	if (tipo == SQLITE_MUTEX_RECURSIVE) pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(&p->m, &a);
	pthread_mutexattr_destroy(&a);
	return p;
}
void apagar_cerrojo(sqlite3_mutex *p) { pthread_mutex_destroy(&p->m); delete p; }
void entrar(sqlite3_mutex *p) { pthread_mutex_lock(&p->m); }
int tentar(sqlite3_mutex *p) { return pthread_mutex_trylock(&p->m) == 0 ? SQLITE_OK : SQLITE_BUSY; }
void sair_cerrojo(sqlite3_mutex *p) { pthread_mutex_unlock(&p->m); }
}

bool sagui_sqlite_hilos()
{
	static const sqlite3_mutex_methods metodos = {iniciar, terminar, criar, apagar_cerrojo, entrar, tentar, sair_cerrojo,
		nullptr, nullptr};
	return sqlite3_threadsafe() && sqlite3_config(SQLITE_CONFIG_MUTEX, &metodos) == SQLITE_OK;
}
