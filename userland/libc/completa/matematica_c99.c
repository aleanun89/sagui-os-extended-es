/* matematica_c99.c - el resto de la <math.h> de C99 (D671).
 *
 * Parte de la libc común (userland/libc). La libm de doble precisión es la del MicroPython (musl, variante
 * x87, QJS_LIBM) y las de precisión simple más usadas están en matematica.c. Aquí va lo que faltaba para
 * que la <cmath> de la libstdc++ (std::nextafter, std::remainder, std::fma, las variantes float y long
 * double de todo...) tenga a quién llamar:
 *   - double: fdim, fma, nextafter, nexttoward, remainder, remquo, ilogb, logb, scalbln;
 *   - float: lo que no estaba, sobre las de double (el resultado se redondea a float);
 *   - long double: es la x87 de 80 bits. Las operaciones exactas (sqrtl, rintl, remainderl, nextafterl,
 *     fmal aproximado, copysignl...) se hacen en 80 bits; las trascendentes (sinl, expl, powl...) calculan
 *     en double, como las que ya había (servidores.c, D477): pierden las cifras de más de la x87.
 * Todas son débiles: un port que trae las suyas gana en el enlace. Las declaraciones están en math.h, en
 * el bloque de SAGUI_LIBC_COMPLETA (los programas de antes no las ven).
 */
#define SAGUI_LIBC_COMPLETA 1
#include <math.h>
#include <limits.h>
#include <stdint.h>

#define FRACA __attribute__((weak))

/* ---- utilidades de la x87 ---- */

static long double x87_sqrt(long double x)
{
    __asm__("fsqrt" : "+t"(x));
    return x;
}

static long double x87_rint(long double x)
{
    __asm__("frndint" : "+t"(x));
    return x;
}

/* Resto IEEE (cociente redondeado al más cercano) con fprem1; *q, los 3 bits bajos del cociente. */
static long double x87_resto(long double x, long double y, int *q)
{
    long double r;
    unsigned short sw;
    __asm__("1: fprem1\n\t"
            "fnstsw %%ax\n\t"
            "testw $0x400, %%ax\n\t"
            "jnz 1b"
            : "=t"(r), "=a"(sw) : "0"(x), "u"(y) : "cc");
    if (q) *q = ((sw >> 9) & 1) | (((sw >> 14) & 1) << 1) | (((sw >> 8) & 1) << 2);
    return r;
}

/* ---- double ---- */

FRACA double fdim(double x, double y)
{
    if (isnan(x) || isnan(y)) return x + y;
    return x > y ? x - y : 0.0;
}

/* Sin la instrucción FMA (i686): el producto en 80 bits (64 de mantisa: el de dos double es exacto) y la
 * suma redondeada una vez a 80 y otra a 64. No siempre es el redondeo único de C99, pero casi. */
FRACA double fma(double x, double y, double z) { return (double)((long double)x * y + z); }

FRACA double nextafter(double x, double y)
{
    union { double f; uint64_t i; } u = { x };
    if (isnan(x) || isnan(y)) return x + y;
    if (x == y) return y;
    if (x == 0) {
        union { double f; uint64_t i; } v = { y };
        u.i = (v.i & (1ULL << 63)) | 1;
        return u.f;
    }
    if ((x < y) == (x > 0)) u.i++;
    else u.i--;
    return u.f;
}

FRACA double nexttoward(double x, long double y)
{
    if (isnan(x) || isnan(y)) return (double)(x + y);
    if ((long double)x == y) return (double)y;
    return nextafter(x, (long double)x < y ? INFINITY : -INFINITY);
}

FRACA double remainder(double x, double y) { return (double)x87_resto(x, y, 0); }

FRACA double remquo(double x, double y, int *quo)
{
    int q;
    double r = (double)x87_resto(x, y, &q);
    *quo = (signbit(x) != signbit(y)) ? -q : q;
    return r;
}

FRACA int ilogb(double x)
{
    if (isnan(x)) return FP_ILOGBNAN;
    if (x == 0) return FP_ILOGB0;
    if (isinf(x)) return INT_MAX;
    int e;
    frexp(x, &e);
    return e - 1;
}

FRACA double logb(double x)
{
    if (isnan(x)) return x;
    if (x == 0) return -INFINITY;
    if (isinf(x)) return INFINITY;
    return (double)ilogb(x);
}

FRACA double scalbln(double x, long n)
{
    if (n > INT_MAX) n = INT_MAX;
    if (n < INT_MIN) n = INT_MIN;
    return scalbn(x, (int)n);
}

/* ---- float: sobre las de double ---- */

FRACA float coshf(float x) { return (float)cosh(x); }
FRACA float sinhf(float x) { return (float)sinh(x); }
FRACA float tanhf(float x) { return (float)tanh(x); }
FRACA float acoshf(float x) { return (float)acosh(x); }
FRACA float asinhf(float x) { return (float)asinh(x); }
FRACA float atanhf(float x) { return (float)atanh(x); }
FRACA float frexpf(float x, int *e) { return (float)frexp(x, e); }
FRACA float ldexpf(float x, int e) { return (float)ldexp(x, e); }
FRACA float modff(float x, float *ip)
{
    double i;
    float r = (float)modf(x, &i);
    *ip = (float)i;
    return r;
}
FRACA float copysignf(float x, float y)
{
    union { float f; uint32_t i; } a = { x }, b = { y };
    a.i = (a.i & 0x7fffffffu) | (b.i & 0x80000000u);
    return a.f;
}
FRACA float erff(float x) { return (float)erf(x); }
FRACA float erfcf(float x) { return (float)erfc(x); }
FRACA float expm1f(float x) { return (float)expm1(x); }
FRACA float log1pf(float x) { return (float)log1p(x); }
FRACA float lgammaf(float x) { return (float)lgamma(x); }
FRACA float tgammaf(float x) { return (float)tgamma(x); }
FRACA float hypotf(float x, float y) { return (float)hypot(x, y); }
FRACA float fdimf(float x, float y) { return (float)fdim(x, y); }
FRACA float fmaf(float x, float y, float z) { return (float)((double)x * y + z); }   /* exacto: el producto cabe en double */
FRACA int ilogbf(float x) { return ilogb(x); }
FRACA float logbf(float x) { return (float)logb(x); }
FRACA float nanf(const char *s) { (void)s; return __builtin_nanf(""); }
FRACA float nearbyintf(float x) { return (float)x87_rint(x); }
FRACA float rintf(float x) { return (float)x87_rint(x); }
FRACA float remainderf(float x, float y) { return (float)x87_resto(x, y, 0); }
FRACA float remquof(float x, float y, int *quo) { return (float)remquo(x, y, quo); }
FRACA float scalbnf(float x, int n) { return (float)scalbn(x, n); }
FRACA float scalblnf(float x, long n) { return (float)scalbln(x, n); }
FRACA float nextafterf(float x, float y)
{
    union { float f; uint32_t i; } u = { x };
    if (isnan(x) || isnan(y)) return x + y;
    if (x == y) return y;
    if (x == 0) {
        union { float f; uint32_t i; } v = { y };
        u.i = (v.i & 0x80000000u) | 1;
        return u.f;
    }
    if ((x < y) == (x > 0)) u.i++;
    else u.i--;
    return u.f;
}
FRACA float nexttowardf(float x, long double y)
{
    if (isnan(x) || isnan(y)) return (float)(x + y);
    if ((long double)x == y) return (float)y;
    return nextafterf(x, (long double)x < y ? INFINITY : -INFINITY);
}

/* ---- long double (x87 de 80 bits) ---- */

/* La representación: 64 bits de mantisa con el bit entero explícito y 16 de signo y exponente. */
union ld80 {
    long double f;
    struct { uint64_t m; uint16_t se; } p;
};

FRACA long double sqrtl(long double x) { return x87_sqrt(x); }
FRACA long double rintl(long double x) { return x87_rint(x); }
FRACA long double nearbyintl(long double x) { return x87_rint(x); }
FRACA long lrintl(long double x) { return (long)x87_rint(x); }
FRACA long long llrintl(long double x) { return (long long)x87_rint(x); }
FRACA long lroundl(long double x) { return (long)roundl(x); }
FRACA long double copysignl(long double x, long double y)
{
    union ld80 a = { x }, b = { y };
    a.p.se = (uint16_t)((a.p.se & 0x7fff) | (b.p.se & 0x8000));
    return a.f;
}
FRACA long double fmodl(long double x, long double y)
{
    long double r;
    __asm__("1: fprem\n\t"
            "fnstsw %%ax\n\t"
            "testw $0x400, %%ax\n\t"
            "jnz 1b"
            : "=t"(r) : "0"(x), "u"(y) : "ax", "cc");
    return r;
}
FRACA long double remainderl(long double x, long double y) { return x87_resto(x, y, 0); }
FRACA long double remquol(long double x, long double y, int *quo)
{
    int q;
    long double r = x87_resto(x, y, &q);
    *quo = (signbit(x) != signbit(y)) ? -q : q;
    return r;
}
FRACA long double fdiml(long double x, long double y)
{
    if (isnan(x) || isnan(y)) return x + y;
    return x > y ? x - y : 0.0L;
}
FRACA long double fmal(long double x, long double y, long double z) { return x * y + z; }
FRACA long double fmaxl(long double x, long double y)
{
    if (isnan(x)) return y;
    if (isnan(y)) return x;
    return x > y ? x : y;
}
FRACA long double fminl(long double x, long double y)
{
    if (isnan(x)) return y;
    if (isnan(y)) return x;
    return x < y ? x : y;
}
FRACA long double nanl(const char *s) { (void)s; return __builtin_nanl(""); }
FRACA long double nextafterl(long double x, long double y)
{
    union ld80 u = { x };
    if (isnan(x) || isnan(y)) return x + y;
    if (x == y) return y;
    if (x == 0) {
        union ld80 v = { y };
        u.p.m = 1;
        u.p.se = v.p.se & 0x8000;
        return u.f;
    }
    unsigned e = u.p.se & 0x7fff;
    if ((x < y) == (x > 0)) {          /* la magnitud crece */
        u.p.m++;
        if (e == 0 && (u.p.m >> 63)) e = 1;                   /* de subnormal a normal */
        else if (u.p.m == 0) { u.p.m = 1ULL << 63; e++; }     /* pasa al exponente siguiente */
    } else {                           /* la magnitud baja */
        if (e > 1 && u.p.m == (1ULL << 63)) { u.p.m = ~0ULL; e--; }
        else if (e == 1 && u.p.m == (1ULL << 63)) { u.p.m--; e = 0; }   /* a subnormal */
        else u.p.m--;
    }
    u.p.se = (uint16_t)((u.p.se & 0x8000) | e);
    return u.f;
}
FRACA long double nexttowardl(long double x, long double y) { return nextafterl(x, y); }
FRACA int ilogbl(long double x)
{
    if (isnan(x)) return FP_ILOGBNAN;
    if (x == 0) return FP_ILOGB0;
    if (isinf(x)) return INT_MAX;
    long double r;
    __asm__("fxtract\n\tfstp %%st(0)" : "=t"(r) : "0"(x));   /* el exponente sin sesgo */
    return (int)r;
}
FRACA long double logbl(long double x)
{
    if (isnan(x)) return x;
    if (x == 0) return -INFINITY;
    if (isinf(x)) return INFINITY;
    return (long double)ilogbl(x);
}
FRACA long double scalbnl(long double x, int n)
{
    long double r;
    long double nn = n;
    __asm__("fscale" : "=t"(r) : "0"(x), "u"(nn));
    return r;
}
FRACA long double scalblnl(long double x, long n)
{
    if (n > INT_MAX) n = INT_MAX;
    if (n < INT_MIN) n = INT_MIN;
    return scalbnl(x, (int)n);
}
FRACA long double ldexpl(long double x, int e) { return scalbnl(x, e); }
FRACA long double frexpl(long double x, int *e)
{
    if (x == 0 || isnan(x) || isinf(x)) { *e = 0; return x; }
    int k = ilogbl(x) + 1;
    *e = k;
    return scalbnl(x, -k);
}
FRACA long double modfl(long double x, long double *ip)
{
    if (isinf(x)) { *ip = x; return copysignl(0.0L, x); }
    long double i = truncl(x);
    *ip = i;
    return copysignl(isnan(x) ? x : x - i, x);
}
FRACA long double hypotl(long double x, long double y) { return x87_sqrt(x * x + y * y); }

/* Las trascendentes, en double. */
FRACA long double acosl(long double x) { return acos((double)x); }
FRACA long double asinl(long double x) { return asin((double)x); }
FRACA long double atanl(long double x) { return atan((double)x); }
FRACA long double atan2l(long double y, long double x) { return atan2((double)y, (double)x); }
FRACA long double cosl(long double x) { return cos((double)x); }
FRACA long double sinl(long double x) { return sin((double)x); }
FRACA long double tanl(long double x) { return tan((double)x); }
FRACA long double coshl(long double x) { return cosh((double)x); }
FRACA long double sinhl(long double x) { return sinh((double)x); }
FRACA long double tanhl(long double x) { return tanh((double)x); }
FRACA long double acoshl(long double x) { return acosh((double)x); }
FRACA long double asinhl(long double x) { return asinh((double)x); }
FRACA long double atanhl(long double x) { return atanh((double)x); }
FRACA long double expl(long double x) { return exp((double)x); }
FRACA long double exp2l(long double x) { return exp2((double)x); }
FRACA long double expm1l(long double x) { return expm1((double)x); }
FRACA long double logl(long double x) { return log((double)x); }
FRACA long double log10l(long double x) { return log10((double)x); }
FRACA long double log1pl(long double x) { return log1p((double)x); }
FRACA long double log2l(long double x) { return log2((double)x); }
FRACA long double powl(long double x, long double y) { return pow((double)x, (double)y); }
FRACA long double cbrtl(long double x) { return cbrt((double)x); }
FRACA long double erfl(long double x) { return erf((double)x); }
FRACA long double erfcl(long double x) { return erfc((double)x); }
FRACA long double lgammal(long double x) { return lgamma((double)x); }
FRACA long double tgammal(long double x) { return tgamma((double)x); }
FRACA void sincosl(long double x, long double *s, long double *c)
{
    double ss, cc;
    sincos((double)x, &ss, &cc);
    *s = ss;
    *c = cc;
}
