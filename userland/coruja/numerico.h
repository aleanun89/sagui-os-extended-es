// SPDX-License-Identifier: GPL-3.0-only
/* numerico.h - algoritmos numéricos puros de Coruja (D626): álgebra lineal, raíces, integrales, EDO.
 * Trabajan con arreglos de double (matrices por filas: a[i*n+j]), sin depender del motor ni del sistema:
 * se compilan igual en el PC (pruebas) y en SaguiOS. Todos devuelven 0 si salió bien y un código distinto si no. */
#ifndef CORUJA_NUMERICO_H
#define CORUJA_NUMERICO_H

#include <stddef.h>

/* Función escalar con contexto: la usan raíces, mínimos e integrales. */
typedef double (*num_f1_t)(void *ctx, double x);
/* Función vectorial y = f(t, y) para las EDO y f(x) para los sistemas de ecuaciones (n entradas, n salidas). */
typedef void (*num_fv_t)(void *ctx, double t, const double *y, double *dy);

/* Reservas de trabajo: con un asignador puesto (el del arena del motor) los bloques vuelven zerados y no hace falta liberarlos. */
typedef void *(*num_alloc_t)(void *ctx, size_t n);
void   num_memoria(num_alloc_t a, void *ctx);

enum { NUM_OK = 0, NUM_SINGULAR = 1, NUM_NO_CONVERGE = 2, NUM_ARGS = 3 };

/* Lineal */
int    num_lu(double *a, int n, int *piv, int *signo);                              /* a se sobrescribe con L\U */
int    num_resolver(const double *a, int n, const double *b, int k, double *x);     /* A X = B (n x k), cuadrada */
int    num_inversa(const double *a, int n, double *inv);
double num_det(const double *a, int n);
int    num_cuadrados_minimos(const double *a, int m, int n, const double *b, int k, double *x);   /* m x n: sobredeterminado o no */
void   num_qr(const double *a, int m, int n, double *q, double *r);                 /* Q m x m, R m x n (Householder) */
int    num_svd(const double *a, int m, int n, double *u, double *s, double *v);     /* U m x p, S p, V n x p, p = min(m,n) */
int    num_rango(const double *a, int m, int n);
int    num_autovalores(const double *a, int n, double *wr, double *wi);             /* matriz general real */
int    num_autosimetrica(const double *a, int n, double *val, double *vec);         /* Jacobi: vec n x n por columnas, val ascendente */
int    num_es_simetrica(const double *a, int n);

/* Una variable */
int    num_brent_raiz(num_f1_t f, void *ctx, double a, double b, double tol, double *raiz);   /* f(a) y f(b) de distinto signo */
int    num_buscar_raiz(num_f1_t f, void *ctx, double x0, double tol, double *raiz);           /* Newton con respaldo de Brent */
int    num_brent_minimo(num_f1_t f, void *ctx, double a, double b, double tol, double *xmin);
double num_derivada(num_f1_t f, void *ctx, double x, int orden);
int    num_integral(num_f1_t f, void *ctx, double a, double b, double tol, double *res, double *err);   /* Gauss-Kronrod 7-15 adaptativo */

/* Sistemas no lineales (Newton amortiguado con Jacobiano por diferencias) */
int    num_sistema(num_fv_t f, void *ctx, int n, double *x, double tol);

/* EDO: Dormand-Prince 5(4) con paso adaptativo; llama a emitir en cada instante pedido */
int    num_ode45(num_fv_t f, void *ctx, int n, const double *y0, double t0, const double *ts, int nt,
                 double rtol, double atol, double *salida /* n x nt, por columnas de tiempo */);

/* Ajuste e interpolación */
int    num_polyfit(const double *x, const double *y, int n, int grado, double *coef);   /* coef descendente, grado+1 */
double num_polyval(const double *coef, int n, double x);
int    num_spline_natural(const double *x, const double *y, int n, double *y2);          /* segundas derivadas */
double num_spline_eval(const double *x, const double *y, const double *y2, int n, double xi);

/* Raíces de un polinomio de coeficientes descendentes: wr, wi de tamaño grado */
int    num_raices(const double *coef, int n, double *wr, double *wi);

/* Fracción continua: mejor p/q con q <= qmax y error relativo <= tol. Devuelve 1 si lo encuentra. */
int    num_fraccion(double x, long qmax, double tol, long *p, long *q);

#endif
