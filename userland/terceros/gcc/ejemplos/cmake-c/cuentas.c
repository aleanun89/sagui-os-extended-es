#include "cuentas.h"

long factorial(int n)
{
    return n < 2 ? 1 : n * factorial(n - 1);
}
