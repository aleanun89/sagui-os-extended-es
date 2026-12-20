// hola.cpp - C++20 con g++ dentro del SaguiOS (D647): iostream, string, vector y algoritmos.
//   g++ -O2 -o holacpp hola.cpp && ./holacpp
#include <algorithm>
#include <iostream>
#include <map>
#include <numeric>
#include <string>
#include <vector>

int main()
{
    std::vector<std::string> palabras{"sagui", "gcc", "dentro", "compila", "c++"};
    std::sort(palabras.begin(), palabras.end());
    std::string unidas;
    for (const auto &p : palabras) unidas += (unidas.empty() ? "" : " ") + p;
    std::map<char, int> letras;
    for (char c : unidas) if (c != ' ') letras[c]++;
    std::vector<int> v(10);
    std::iota(v.begin(), v.end(), 1);
    int suma = std::accumulate(v.begin(), v.end(), 0);
    std::cout << "Hola desde g++ dentro del SaguiOS" << std::endl;
    std::cout << "ordenadas: " << unidas << std::endl;
    std::cout << "suma 1..10 = " << suma << ", letras distintas = " << letras.size() << std::endl;
    try {
        throw std::runtime_error("excepcion capturada");
    } catch (const std::exception &e) {
        std::cout << "bien: " << e.what() << std::endl;
    }
    return 0;
}
