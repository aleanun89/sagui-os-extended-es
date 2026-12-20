#include "palabras.h"
#include <algorithm>

std::vector<std::string> ordenar(std::vector<std::string> v)
{
    std::ranges::sort(v);
    return v;
}
