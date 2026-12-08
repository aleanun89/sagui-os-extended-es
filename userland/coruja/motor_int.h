// SPDX-License-Identifier: GPL-3.0-only
/* motor_int.h - estructuras internas del motor de Coruja, compartidas entre motor.c y motor_fun.c (D626). */
#ifndef CORUJA_MOTOR_INT_H
#define CORUJA_MOTOR_INT_H

#include <setjmp.h>
#include <stddef.h>
#include "motor.h"
#include "numerico.h"

enum { V_MAT, V_STR, V_FUN };

typedef struct valor {
    int     tipo;
    int     f, c;          /* filas y columnas; el almacenamiento es por columnas, como Scilab */
    int     es_bool;       /* se muestra como T/F y sirve de máscara */
    double *re, *im;       /* im == NULL: real */
    char   *txt;           /* V_STR y V_FUN */
} valor_t;

#define N_(v) ((v)->f * (v)->c)
#define EL_RE(v, i, j) ((v)->re[(i) + (j) * (v)->f])

/* nodos del árbol */
enum { N_NUM, N_STR, N_ID, N_BIN, N_UNA, N_TRANSP, N_LLAM, N_RANGO, N_MATRIZ, N_FILA, N_DOLAR, N_DOSPUNTOS,
       S_EXPR, S_ASIG, S_IF, S_FOR, S_WHILE, S_BREAK, S_CONT, S_RETURN, S_FUNC, S_BLOQUE, S_SELECT };

typedef struct nodo {
    int          tipo, op, mostrar, linea;
    double       num;
    char        *s;
    struct nodo *a, *b, *c;
    struct nodo **l;
    int          n;
    char       **nombres;   /* S_FUNC: parámetros; luego salidas */
    int          np, ns;
} nodo_t;

typedef struct { char nombre[32]; valor_t *v; } var_t;
typedef struct { var_t *vars; int n, cap; int nargin, nargout; } ambito_t;

typedef struct apool { struct apool *sig; size_t usado, tam; } apool_t;
typedef struct { char nombre[32]; nodo_t *def; apool_t *pool; } ufun_t;

typedef struct trozo { struct trozo *sig; size_t usado, tam; } trozo_t;
typedef struct { trozo_t *t; size_t usado; } marca_t;

struct motor {
    jmp_buf       salto;
    char          err[256];
    trozo_t      *arena;
    ambito_t     *ambitos;
    int           nambitos, cap_ambitos;
    ufun_t       *ufuns;
    int           nufuns, cap_ufuns;
    double        dolar;           /* valor de $ dentro de un índice */
    int           en_indice;
    int           nivel;           /* profundidad de llamadas */
    long          pasos, limite;
    int           interrumpido;
    int           salir;
    int           tolerante;       /* los gráficos: un valor complejo en un punto es un hueco (NaN), no un error */
    int           digitos;         /* cifras significativas al mostrar */
    int           modo_frac;
    int           semilla_ini;
    unsigned long long estado_rand;
    motor_emitir_t emitir; void *emitir_ctx;
    motor_exportar_t exportar; void *exportar_ctx;
    figura_t      fig;
    apool_t      *pool_a;          /* nodos y símbolos del análisis en curso (se liberan al acabar la orden) */
};

typedef int (*bifn_t)(motor_t *m, int na, valor_t **a, int nout, valor_t **out);
typedef struct { const char *nombre; int min, max; bifn_t fn; const char *ayuda; } builtin_t;
extern const builtin_t motor_builtins[];
extern const int motor_n_builtins;

/* errores */
void   m_error(motor_t *m, const char *fmt, ...) __attribute__((noreturn, format(printf, 2, 3)));
void   m_emitir(motor_t *m, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* memoria del ciclo de evaluación */
void  *m_alloc(motor_t *m, size_t n);
marca_t m_marca(motor_t *m);
void   m_soltar(motor_t *m, marca_t k);

/* valores */
valor_t *v_mat(motor_t *m, int f, int c, int cplx);
valor_t *v_real(motor_t *m, double x);
valor_t *v_cplx(motor_t *m, double re, double im);
valor_t *v_bool(motor_t *m, int b);
valor_t *v_str(motor_t *m, const char *s);
valor_t *v_vacio(motor_t *m);
valor_t *v_copia(motor_t *m, const valor_t *v);
valor_t *v_desde_filas(motor_t *m, const double *a, int f, int c);   /* a por filas */
double  *v_a_filas(motor_t *m, const valor_t *v);                     /* copia por filas (solo parte real) */
void     v_simplificar(valor_t *v);                                   /* quita im si es todo cero */
int      v_es_escalar(const valor_t *v);
int      v_es_vector(const valor_t *v);
double   v_escalar(motor_t *m, const valor_t *v, const char *quien);
int      v_entero(motor_t *m, const valor_t *v, const char *quien);
const char *v_texto(motor_t *m, const valor_t *v, const char *quien);
void     v_exigir_real(motor_t *m, const valor_t *v, const char *quien);
const char *v_dim(motor_t *m, const valor_t *v);

/* llamables: funciones de usuario, integradas o expresiones en x */
typedef struct llam llam_t;
llam_t  *llam_preparar(motor_t *m, const valor_t *f, int nparam);
double   llam_real(motor_t *m, llam_t *c, double x);
int      llam_vec(motor_t *m, llam_t *c, double t, const double *y, int n, double *dy);   /* f(t,y) o f(y) */
int      llam_vec_x(motor_t *m, llam_t *c, const double *x, int n, double *fx);           /* f(x vector) -> vector */
const char *llam_texto(llam_t *c);

/* operaciones usadas por las integradas */
valor_t *op_binaria(motor_t *m, int op, valor_t *a, valor_t *b);
valor_t *op_matmul(motor_t *m, valor_t *a, valor_t *b);
valor_t *v_transp(motor_t *m, valor_t *a, int conj);
valor_t *llamar_funcion(motor_t *m, const char *nombre, int na, valor_t **a);   /* 1 salida, sin error si no hay */
void     formatear_valor(motor_t *m, const valor_t *v, const char *nombre, char **sal, size_t *tam, size_t *cap);
void     formato_num(motor_t *m, double x, char *buf, int tam);
void     formato_cplx(motor_t *m, double re, double im, char *buf, int tam);
void     sal_agregar(char **s, size_t *tam, size_t *cap, const char *t);

/* variables */
valor_t *var_buscar(motor_t *m, const char *nombre);
void     var_poner(motor_t *m, const char *nombre, const valor_t *v);
int      funcion_existe(motor_t *m, const char *nombre);
void     fig_cambio(motor_t *m);

#endif
