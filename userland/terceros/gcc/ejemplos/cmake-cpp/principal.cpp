#include <atomic>
#include <iostream>
#include <thread>
#include "palabras.h"

const char *de_cmake();   // generado.cpp

int main()
{
    std::atomic<int> suma{0};
    std::vector<std::thread> hilos;
    for (int i = 1; i <= 4; i++) hilos.emplace_back([&suma, i] { suma += i; });
    for (auto &h : hilos) h.join();
    std::cout << "Hola desde un proyecto de C++ hecho con CMake: " << de_cmake() << '\n';
    for (const auto &p : ordenar({"sagui", "cmake", "make", "gcc"})) std::cout << p << ' ';
    std::cout << "suma de los hilos " << suma << '\n';
    return suma == 10 ? 0 : 1;
}
