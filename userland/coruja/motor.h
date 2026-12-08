// SPDX-License-Identifier: GPL-3.0-only
/* motor.h - interfaz pública del motor de Coruja (D626): intérprete con sintaxis cercana a la de Scilab.
 * No depende de SaguiOS: usa solo la libc (stdio, stdlib, string, math, setjmp), así que la misma fuente se
 * prueba en el PC (tests/coruja_unidad.c) y corre en el sistema (userland/programas/coruja.c). */
#ifndef CORUJA_MOTOR_H
#define CORUJA_MOTOR_H

typedef struct motor motor_t;

/* Qué se dibuja: una curva puede ser una lista de puntos o una función que se vuelve a muestrear al hacer zoom. */
#define TRAZA_MAX 24
typedef struct {
    char     nombre[40];
    int      n;                 /* puntos en x[], y[] (0 si es solo función) */
    double  *x, *y;
    char     funcion[96];       /* texto de la función a muestrear en el intervalo visible (vacío = solo puntos) */
    int      color;             /* índice de la paleta, 0..11 */
    int      linea;             /* 0 sin línea, 1 continua, 2 discontinua */
    int      marca;             /* 0 sin marcas, 1 círculo, 2 cruz, 3 cuadrado */
    double   a, b;              /* intervalo de la función (si lo tiene) */
} traza_t;

typedef struct {
    double x, y;
    char   texto[24];
    int    color;
} punto_t;

typedef struct {
    traza_t trazas[TRAZA_MAX];
    int     n;
    punto_t puntos[64];         /* raíces, extremos y otros puntos marcados */
    int     np;
    char    titulo[80], etiqueta_x[48], etiqueta_y[48];
    int     rejilla, leyenda;
    int     limites_fijos;      /* 1 = xmin, xmax, ymin, ymax valen */
    double  xmin, xmax, ymin, ymax;
    int     version;            /* sube con cada cambio: el dibujo sabe cuándo repintar */
} figura_t;

typedef void (*motor_emitir_t)(void *ctx, const char *texto);
typedef int  (*motor_exportar_t)(void *ctx, const figura_t *fig, const char *ruta);   /* xs2png: 0 = bien */

motor_t   *motor_nuevo(void);
void       motor_liberar(motor_t *m);
void       motor_salida(motor_t *m, motor_emitir_t f, void *ctx);
void       motor_gancho_exportar(motor_t *m, motor_exportar_t f, void *ctx);
/* Ejecuta un texto de varias líneas. 0 = bien; -1 = error (el mensaje en motor_error); 1 = pidió salir (quit). */
int        motor_ejecutar(motor_t *m, const char *texto);
int        motor_ejecutar_archivo(motor_t *m, const char *ruta);
const char *motor_error(const motor_t *m);
/* 1 si el texto deja un bloque (if, for, while, function) o un paréntesis sin cerrar: hay que seguir pidiendo líneas. */
int        motor_incompleto(const char *texto);
/* Evalúa una expresión a un número real (para la interfaz). 0 = bien. */
int        motor_evaluar_real(motor_t *m, const char *expr, double *resultado);
/* Evalúa un texto-función f(x) en n puntos: usa la variable x (o el nombre de una función). 0 = bien. */
int        motor_muestrear(motor_t *m, const char *funcion, const double *x, int n, double *y);
/* Límites de pasos de ejecución (0 = sin límite); evita que un bucle infinito cuelgue la ventana. */
void       motor_limite_pasos(motor_t *m, long pasos);
void       motor_interrumpir(motor_t *m);

/* Lee una variable numérica (para pruebas y para la interfaz). 0 = bien. */
int        motor_valor_matriz(motor_t *m, const char *nombre, int *f, int *c, const double **re, const double **im);

figura_t  *motor_figura(motor_t *m);
/* Completar: rellena lista con hasta max nombres (funciones y variables) que empiezan por prefijo. */
int        motor_completar(const motor_t *m, const char *prefijo, const char **lista, int max);
/* Ayuda de una función: devuelve texto (sintaxis y descripción) o NULL. */
const char *motor_ayuda(const char *nombre);
int        motor_n_funciones(void);
const char *motor_nombre_funcion(int i);
/* Variables definidas: n y nombre; para el panel de la ventana. */
int        motor_n_variables(const motor_t *m);
const char *motor_nombre_variable(const motor_t *m, int i);
/* Texto de una variable ya formateado en una línea (para el panel). */
void       motor_resumen_variable(motor_t *m, int i, char *buf, int tam);

#endif
