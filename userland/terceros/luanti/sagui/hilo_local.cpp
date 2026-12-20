// SPDX-License-Identifier: LGPL-2.1-or-later
// hilo_local.cpp - ver hilo_local.h (D675).
#include "hilo_local.h"
#include <cstdio>
#include <cstdlib>

HiloLocalVaga g_hilo_local[65];
static void (*g_destruir[HILO_LOCAL_VARS])(void *);
static std::atomic<int> g_n;
static std::atomic_flag g_cerrojo;

int hilo_local_registrar(std::atomic<int> &mi, void (*destruir)(void *))
{
	while (g_cerrojo.test_and_set(std::memory_order_acquire)) {}
	int i = mi.load(std::memory_order_relaxed);
	if (i < 0) {
		i = g_n++;
		if (i >= HILO_LOCAL_VARS) {
			std::fputs("luanti: faltan huecos en hilo_local (HILO_LOCAL_VARS)\n", stderr);
			std::abort();
		}
		g_destruir[i] = destruir;
		mi.store(i, std::memory_order_release);
	}
	g_cerrojo.clear(std::memory_order_release);
	return i;
}

// En orden inverso al de registro: los flujos del registro (los primeros) se sueltan los últimos.
void hilo_local_fin()
{
	HiloLocalVaga &v = hilo_local_vaga();
	for (int i = HILO_LOCAL_VARS - 1; i >= 0; i--) {
		void *p = v.valor[i];
		v.valor[i] = nullptr;
		if (p)
			g_destruir[i](p);
	}
}
