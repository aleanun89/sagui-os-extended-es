// SPDX-License-Identifier: LGPL-2.1-or-later
// hilo_local.h - sustituto de thread_local para Luanti en SaguiOS (D675).
//
// El g++ compila thread_local con %gs y el SaguiOS no prepara un segmento de TLS por hilo (límite de la D671). OpenRCT2 lo
// resolvió con estáticos porque dibuja con un solo hilo; Luanti no puede: el servidor, los generadores de mapa, la red y las
// mallas son hilos de verdad que usan a la vez los mismos nombres (los flujos del registro, los contextos de la zstd, las
// colas de la luz). Aquí cada HiloLocal<T> tiene un objeto por hilo, creado la primera vez que el hilo lo usa y destruido
// por hilo_local_fin(), que Thread::threadProc llama al acabar el hilo.
//
// El hilo se reconoce por su pila, sin llamada al sistema: el kernel da a cada hilo una vaga de 1 MB desde USUARIO_HILOS
// (kernel/inc/paginacao.h, 64 vagas); lo que no está ahí es el hilo principal. Vale para hilos con la pila del kernel (hasta
// 960 KB), que son los de std::thread.
#pragma once
#include <atomic>
#include <cstdint>

constexpr int HILO_LOCAL_VARS = 32;
struct HiloLocalVaga { void *valor[HILO_LOCAL_VARS]; };
extern HiloLocalVaga g_hilo_local[65];
int hilo_local_registrar(std::atomic<int> &i, void (*destruir)(void *));
void hilo_local_fin();

inline HiloLocalVaga &hilo_local_vaga()
{
	uint32_t sp;
	__asm__("movl %%esp, %0" : "=r"(sp));
	uint32_t v = (sp - 0xDC000000u) >> 20;
	return g_hilo_local[v < 64 ? v + 1 : 0];
}

// Con constructor constexpr: los globales (los flujos del registro) valen desde antes de cualquier constructor estático, como
// los thread_local de verdad; el hueco se pide en el primer uso.
template <class T> class HiloLocal {
	std::atomic<int> m_i{-1};
	T *(*m_criar)();
public:
	constexpr explicit HiloLocal(T *(*criar)()) : m_criar(criar) {}
	T &get()
	{
		int i = m_i.load(std::memory_order_acquire);
		if (i < 0) [[unlikely]]
			i = hilo_local_registrar(m_i, [](void *p) { delete static_cast<T *>(p); });
		void *&p = hilo_local_vaga().valor[i];
		if (!p) [[unlikely]]
			p = m_criar();
		return *static_cast<T *>(p);
	}
};

// Dentro de una función: HILO_LOCAL(std::vector<u64>, logged); equivale a «thread_local std::vector<u64> logged;»
#define HILO_LOCAL(T, nome, ...) \
	static __constinit HiloLocal<T> nome##_hl([]() -> T * { return new T(__VA_ARGS__); }); \
	T &nome = nome##_hl.get()
