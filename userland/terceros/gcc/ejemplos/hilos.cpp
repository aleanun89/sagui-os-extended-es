// hilos.cpp - hilos de C++ con g++ dentro del SaguiOS (D647): std::thread, std::mutex y thread_local (el SaguiOS no
// tiene TLS: el GCC de dentro lo emula, emutls de la libgcc, y cada hilo ve su copia).
//   g++ -O2 -o hilos hilos.cpp && ./hilos
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>

thread_local int propio = 5;
static std::mutex cerrojo;
static long total = 0;

int main() {
    propio = 7;
    std::vector<std::thread> hilos;
    for (int i = 1; i <= 4; i++)
        hilos.emplace_back([i] {
            propio += i;                                  // la copia de este hilo: 5 + i
            long suma = 0;
            for (int k = 1; k <= 1000; k++) suma += k;
            std::lock_guard<std::mutex> g(cerrojo);
            total += suma + propio;
        });
    for (auto &h : hilos) h.join();
    // 4 * 500500 + (6 + 7 + 8 + 9) = 2002030; el hilo principal conserva su 7
    std::printf("total %ld, propio del principal %d\n", total, propio);
    return total == 2002030 && propio == 7 ? 0 : 1;
}
