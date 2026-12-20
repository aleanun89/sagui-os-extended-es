/* math.h - funciones matemáticas (D184).
 *
 * Parte de la libc común (userland/libc, D210; nació con NetSurf, D184)
 * sobre la libsagui; las funciones están en los .c de userland/libc/. */
#ifndef NS_MATH_H
#define NS_MATH_H

typedef float float_t;
typedef double double_t;
#define NAN        __builtin_nanf("")
#define INFINITY   __builtin_inff()
#define HUGE_VAL   __builtin_huge_val()
#define HUGE_VALF  __builtin_huge_valf()
#define M_E        2.7182818284590452354
#define M_LOG2E    1.4426950408889634074
#define M_LOG10E   0.43429448190325182765
#define M_LN2      0.69314718055994530942
#define M_LN10     2.30258509299404568402
#define M_PI       3.14159265358979323846
#define M_PI_2     1.57079632679489661923
#define M_PI_4     0.78539816339744830962
#define M_SQRT2    1.41421356237309504880
#define isnan(x)      __builtin_isnan(x)
#define isinf(x)      __builtin_isinf(x)
#define isfinite(x)   __builtin_isfinite(x)
#define isnormal(x)   __builtin_isnormal(x)
#define signbit(x)    __builtin_signbit(x)
#define fpclassify(x) __builtin_fpclassify(FP_NAN, FP_INFINITE, FP_NORMAL, FP_SUBNORMAL, FP_ZERO, x)
#define FP_NAN       0
#define FP_INFINITE  1
#define FP_ZERO      2
#define FP_SUBNORMAL 3
#define FP_NORMAL    4
/* Doble precisión: la libm del MicroPython (musl, variante x87). */
double sqrt(double);
double fabs(double);
double floor(double), ceil(double), trunc(double), rint(double), nearbyint(double), round(double);
double fmod(double, double), modf(double, double *), copysign(double, double);
double frexp(double, int *), ldexp(double, int), scalbn(double, int);
double sin(double), cos(double), tan(double);
double asin(double), acos(double), atan(double), atan2(double, double);
double sinh(double), cosh(double), tanh(double);
double asinh(double), acosh(double), atanh(double);
double exp(double), expm1(double), log(double), log1p(double), log2(double), log10(double);
double pow(double, double);
double erf(double), erfc(double), tgamma(double), lgamma(double);
double nan(const char *);
double fmin(double, double), fmax(double, double), hypot(double, double), cbrt(double);
float hypotf(float, float);   /* la define (débil) raylib/plataforma/matematica_extra.c; GCC 15 no admite usarla sin declarar */
long   lround(double);
long   lrint(double);
/* Precisión simple: libc/matematica.c, a partir de las dobles. */
float sqrtf(float), fabsf(float), floorf(float), ceilf(float), roundf(float), truncf(float);
float sinf(float), cosf(float), tanf(float), atanf(float), atan2f(float, float);
float powf(float, float), fmodf(float, float), fminf(float, float), fmaxf(float, float);
float expf(float), logf(float);
long  lroundf(float);
double exp2(double), j1(double);
void sincos(double, double *, double *);
void sincosf(float, float *, float *);
float exp2f(float), log2f(float), log10f(float), cbrtf(float), asinf(float), acosf(float);
long  lrintf(float);
long long llrint(double), llround(double), llrintf(float), llroundf(float);
/* D477: long double es la x87 de 80 bits, pero aquí las funciones de long double calculan en double (servidores.c) */
long double ceill(long double), floorl(long double), roundl(long double), truncl(long double), fabsl(long double);
long long llroundl(long double);
long double strtold(const char *s, char **fin);

/* D671: el resto de la <math.h> de C99 (completa/matematica_c99.c), para el C++ completo (la libstdc++) y para
 * quien lo pida con -DSAGUI_LIBC_COMPLETA. Los programas de antes no ven estas declaraciones: alguno
 * define las suyas con otra firma. */
#ifdef SAGUI_LIBC_COMPLETA
#define HUGE_VALL  __builtin_huge_vall()
#define FP_ILOGB0   (-2147483647 - 1)
#define FP_ILOGBNAN (-2147483647 - 1)
#define MATH_ERRNO     1
#define MATH_ERREXCEPT 2
#define math_errhandling MATH_ERRNO
#define isgreater(x, y)      __builtin_isgreater(x, y)
#define isgreaterequal(x, y) __builtin_isgreaterequal(x, y)
#define isless(x, y)         __builtin_isless(x, y)
#define islessequal(x, y)    __builtin_islessequal(x, y)
#define islessgreater(x, y)  __builtin_islessgreater(x, y)
#define isunordered(x, y)    __builtin_isunordered(x, y)
double fdim(double, double), fma(double, double, double), nextafter(double, double), nexttoward(double, long double);
double remainder(double, double), remquo(double, double, int *), logb(double), scalbln(double, long);
int    ilogb(double);
float coshf(float), sinhf(float), tanhf(float), acoshf(float), asinhf(float), atanhf(float);
float frexpf(float, int *), ldexpf(float, int), modff(float, float *), copysignf(float, float);
float erff(float), erfcf(float), expm1f(float), log1pf(float), lgammaf(float), tgammaf(float);
float fdimf(float, float), fmaf(float, float, float), logbf(float), nanf(const char *);
float nearbyintf(float), rintf(float), remainderf(float, float), remquof(float, float, int *);
float scalbnf(float, int), scalblnf(float, long), nextafterf(float, float), nexttowardf(float, long double);
int   ilogbf(float);
long double sqrtl(long double), rintl(long double), nearbyintl(long double), copysignl(long double, long double);
long double fmodl(long double, long double), remainderl(long double, long double), remquol(long double, long double, int *);
long double fdiml(long double, long double), fmal(long double, long double, long double);
long double fmaxl(long double, long double), fminl(long double, long double), nanl(const char *);
long double nextafterl(long double, long double), nexttowardl(long double, long double);
long double logbl(long double), scalbnl(long double, int), scalblnl(long double, long), ldexpl(long double, int);
long double frexpl(long double, int *), modfl(long double, long double *), hypotl(long double, long double);
long double acosl(long double), asinl(long double), atanl(long double), atan2l(long double, long double);
long double cosl(long double), sinl(long double), tanl(long double);
long double coshl(long double), sinhl(long double), tanhl(long double);
long double acoshl(long double), asinhl(long double), atanhl(long double);
long double expl(long double), exp2l(long double), expm1l(long double);
long double logl(long double), log10l(long double), log1pl(long double), log2l(long double);
long double powl(long double, long double), cbrtl(long double), erfl(long double), erfcl(long double);
long double lgammal(long double), tgammal(long double);
long   lrintl(long double), lroundl(long double);
long long llrintl(long double);
int    ilogbl(long double);
void   sincosl(long double, long double *, long double *);
#endif
#endif
