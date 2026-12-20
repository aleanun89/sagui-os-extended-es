#!/bin/sh
# Comprobacion de equivalencia de coma flotante entre -m32 con SSE y 64 bits.
set -e

cat > /tmp/fp.c <<'EOF'
#include <stdio.h>
#include <string.h>

int main(void)
{
    float a = 1.1f, b = 2.2f, c;
    double d;
    unsigned int bits;

    c = a / b;
    memcpy(&bits, &c, sizeof(bits));
    printf("float_div=%08x\n", bits);

    d = (double)a * 0.1 + 1.0 / 3.0;
    printf("double_mix=%.17g\n", d);

    c = (float)((int)(1234 * (0.9 + (500 / (10.0001 * 1000))) * 1000));
    memcpy(&bits, &c, sizeof(bits));
    printf("mixed=%08x\n", bits);

    return 0;
}
EOF

echo "--- 32 bits con SSE (-msse2 -mfpmath=sse) ---"
gcc -m32 -O2 -msse2 -mfpmath=sse /tmp/fp.c -o /tmp/fp32
/tmp/fp32

echo "--- 32 bits con x87 (por defecto, sin -mfpmath) ---"
gcc -m32 -O2 /tmp/fp.c -o /tmp/fp32x87
/tmp/fp32x87

echo "--- 64 bits (SSE por defecto) ---"
gcc -O2 /tmp/fp.c -o /tmp/fp64
/tmp/fp64
