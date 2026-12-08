// SPDX-License-Identifier: GPL-3.0-only
/* motor.c - intérprete de Coruja (D626): valores, analizador léxico y sintáctico, evaluación y formato.
 * Sintaxis cercana a la de Scilab: matrices con [ ], rangos a:p:b, A', .* ./ .^, A\b, $ en los índices,
 * if/for/while/select, function ... endfunction, deff, scripts .sce. Los números son double (reales y complejos). */
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "motor_int.h"

#define MAX_ELEM 4000000
#define PROF_MAX 80

/* ======================================================================= memoria */

#define TROZO 262144

static void *num_arena(void *ctx, size_t n) { return m_alloc(ctx, n); }

void *m_alloc(motor_t *m, size_t n)
{
    n = (n + 15) & ~(size_t)15;
    trozo_t *t = m->arena;
    if (!t || t->usado + n > t->tam) {
        size_t tam = n + sizeof(trozo_t) > TROZO ? n + sizeof(trozo_t) : TROZO;
        trozo_t *nuevo = malloc(tam + 16);
        if (!nuevo) m_error(m, "memoria insuficiente");
        nuevo->sig = m->arena; nuevo->usado = (sizeof(trozo_t) + 15) & ~(size_t)15; nuevo->tam = tam;
        m->arena = t = nuevo;
    }
    void *p = (char *)t + t->usado;
    t->usado += n;
    memset(p, 0, n);
    return p;
}

marca_t m_marca(motor_t *m) { marca_t k = { m->arena, m->arena ? m->arena->usado : 0 }; return k; }

void m_soltar(motor_t *m, marca_t k)
{
    while (m->arena && m->arena != k.t) { trozo_t *s = m->arena->sig; free(m->arena); m->arena = s; }
    if (m->arena) m->arena->usado = k.usado;
}

void m_error(motor_t *m, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m->err, sizeof m->err, fmt, ap);
    va_end(ap);
    longjmp(m->salto, 1);
}

void m_emitir(motor_t *m, const char *fmt, ...)
{
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (m->emitir) m->emitir(m->emitir_ctx, b);
}

/* ======================================================================= valores */

static valor_t *v_nuevo(motor_t *m, int tipo, int f, int c, int cplx, size_t extra)
{
    if (f < 0 || c < 0 || (double)f * c > MAX_ELEM) m_error(m, "matriz demasiado grande (%dx%d)", f, c);
    size_t n = (size_t)f * c;
    size_t tam = sizeof(valor_t) + n * sizeof(double) * (cplx ? 2 : 1) + extra + 16;
    valor_t *v = m_alloc(m, tam);
    v->tipo = tipo; v->f = f; v->c = c;
    char *base = (char *)(v + 1);
    base = (char *)(((size_t)base + 7) & ~(size_t)7);
    if (tipo == V_MAT) { v->re = (double *)base; if (cplx) v->im = v->re + n; }
    else v->txt = base;
    return v;
}

valor_t *v_mat(motor_t *m, int f, int c, int cplx) { return v_nuevo(m, V_MAT, f, c, cplx, 0); }
valor_t *v_real(motor_t *m, double x) { valor_t *v = v_nuevo(m, V_MAT, 1, 1, 0, 0); v->re[0] = x; return v; }
valor_t *v_cplx(motor_t *m, double re, double im)
{
    if (im == 0) return v_real(m, re);
    valor_t *v = v_nuevo(m, V_MAT, 1, 1, 1, 0);
    v->re[0] = re; v->im[0] = im;
    return v;
}
valor_t *v_bool(motor_t *m, int b) { valor_t *v = v_real(m, b ? 1 : 0); v->es_bool = 1; return v; }
valor_t *v_vacio(motor_t *m) { return v_nuevo(m, V_MAT, 0, 0, 0, 0); }
valor_t *v_str(motor_t *m, const char *s)
{
    size_t n = strlen(s);
    valor_t *v = v_nuevo(m, V_STR, 1, 1, 0, n + 1);
    memcpy(v->txt, s, n + 1);
    return v;
}

valor_t *v_copia(motor_t *m, const valor_t *o)
{
    valor_t *v;
    if (o->tipo == V_MAT) {
        v = v_nuevo(m, V_MAT, o->f, o->c, o->im != NULL, 0);
        memcpy(v->re, o->re, sizeof(double) * N_(o));
        if (o->im) memcpy(v->im, o->im, sizeof(double) * N_(o));
    } else {
        v = v_nuevo(m, o->tipo, o->f, o->c, 0, strlen(o->txt) + 1);
        strcpy(v->txt, o->txt);
    }
    v->es_bool = o->es_bool;
    return v;
}

valor_t *v_desde_filas(motor_t *m, const double *a, int f, int c)
{
    valor_t *v = v_mat(m, f, c, 0);
    for (int i = 0; i < f; i++) for (int j = 0; j < c; j++) v->re[i + j * f] = a[i * c + j];
    return v;
}

double *v_a_filas(motor_t *m, const valor_t *v)
{
    double *a = m_alloc(m, sizeof(double) * (N_(v) + 1));
    for (int i = 0; i < v->f; i++) for (int j = 0; j < v->c; j++) a[i * v->c + j] = v->re[i + j * v->f];
    return a;
}

void v_simplificar(valor_t *v)
{
    if (v->tipo != V_MAT || !v->im) return;
    for (int i = 0; i < N_(v); i++) if (v->im[i] != 0) return;
    v->im = NULL;
}

int v_es_escalar(const valor_t *v) { return v->tipo == V_MAT && v->f == 1 && v->c == 1; }
int v_es_vector(const valor_t *v) { return v->tipo == V_MAT && (v->f == 1 || v->c == 1) && N_(v) >= 1; }

const char *v_dim(motor_t *m, const valor_t *v)
{
    char *b = m_alloc(m, 32);
    snprintf(b, 32, "%dx%d", v->f, v->c);
    return b;
}

void v_exigir_real(motor_t *m, const valor_t *v, const char *quien)
{
    if (v->tipo != V_MAT) m_error(m, "%s: se esperaba un número o una matriz", quien);
    if (v->im) for (int i = 0; i < N_(v); i++) if (v->im[i] != 0) m_error(m, "%s: no admite números complejos", quien);
}

double v_escalar(motor_t *m, const valor_t *v, const char *quien)
{
    if (v->tipo != V_MAT || N_(v) != 1) m_error(m, "%s: se esperaba un número (no una matriz %s)", quien, v->tipo == V_MAT ? v_dim(m, v) : "ni texto");
    if (v->im && v->im[0] != 0) m_error(m, "%s: se esperaba un número real", quien);
    return v->re[0];
}

int v_entero(motor_t *m, const valor_t *v, const char *quien)
{
    double x = v_escalar(m, v, quien);
    if (x != floor(x) || fabs(x) > 2e9) m_error(m, "%s: se esperaba un entero (recibió %g)", quien, x);
    return (int)x;
}

const char *v_texto(motor_t *m, const valor_t *v, const char *quien)
{
    if (v->tipo != V_STR && v->tipo != V_FUN) m_error(m, "%s: se esperaba un texto", quien);
    return v->txt;
}

/* ======================================================================= analizador léxico */

enum { T_FIN, T_NUM, T_ID, T_STR, T_OP, T_NL };

typedef struct {
    int    tipo;
    double num;
    char  *s;
    int    espa;      /* hay espacio antes */
    int    espd;      /* hay espacio después */
    int    linea;
} tok_t;

typedef struct {
    motor_t *m;
    tok_t   *tk;
    int      n, cap, pos;
    int      mat;          /* >0 dentro de un [ ] (no dentro de paréntesis interiores) */
    const char *fuente;
    int      prof;
} analiz_t;

static void *pool_alloc(motor_t *m, apool_t **pp, size_t n)
{
    n = (n + 15) & ~(size_t)15;
    apool_t *t = *pp;
    if (!t || t->usado + n > t->tam) {
        size_t tam = n + sizeof(apool_t) + 16 > 65536 ? n + sizeof(apool_t) + 16 : 65536;
        apool_t *nuevo = malloc(tam);
        if (!nuevo) m_error(m, "memoria insuficiente");
        nuevo->sig = *pp; nuevo->usado = (sizeof(apool_t) + 15) & ~(size_t)15; nuevo->tam = tam;
        *pp = t = nuevo;
    }
    void *r = (char *)t + t->usado;
    t->usado += n;
    memset(r, 0, n);
    return r;
}

static void pool_liberar(apool_t **pp)
{
    while (*pp) { apool_t *s = (*pp)->sig; free(*pp); *pp = s; }
}

static void *a_alloc(analiz_t *p, size_t n) { return pool_alloc(p->m, &p->m->pool_a, n); }

static char *a_copiar(analiz_t *p, const char *s, size_t n)
{
    char *r = a_alloc(p, n + 1);
    memcpy(r, s, n);
    return r;
}

static void tok_agregar(analiz_t *p, tok_t t)
{
    if (p->n == p->cap) {
        int nc = p->cap ? p->cap * 2 : 128;
        tok_t *nt = a_alloc(p, sizeof(tok_t) * nc);
        if (p->n) memcpy(nt, p->tk, sizeof(tok_t) * p->n);
        p->tk = nt; p->cap = nc;
    }
    p->tk[p->n++] = t;
}

static int es_palabra_cierre(const char *s)
{
    return !strcmp(s, "end") || !strcmp(s, "endfunction") || !strcmp(s, "else") || !strcmp(s, "elseif") || !strcmp(s, "case");
}

static void lexar(analiz_t *p, const char *src)
{
    char pila[64];
    int np = 0, linea = 1, espa = 0;
    const char *c = src;
    p->fuente = src;
    while (*c) {
        if (*c == ' ' || *c == '\t' || *c == '\r') { espa = 1; c++; continue; }
        tok_t t = { 0 };
        t.espa = espa; t.linea = linea;
        espa = 0;
        if (c[0] == '.' && c[1] == '.' && c[2] == '.') {          /* continuación de línea */
            while (*c && *c != '\n') c++;
            if (*c) { c++; linea++; }
            espa = 1;
            continue;
        }
        if (c[0] == '/' && c[1] == '/') { while (*c && *c != '\n') c++; continue; }
        if (*c == '\n') {
            c++; linea++;
            if (np > 0 && pila[np - 1] == '(') { espa = 1; continue; }
            t.tipo = np > 0 ? T_OP : T_NL;
            if (np > 0) {
                /* en una matriz el salto de línea separa filas, salvo tras ; o , o [ */
                if (p->n > 0 && p->tk[p->n - 1].tipo == T_OP && (p->tk[p->n - 1].s[0] == ';' || p->tk[p->n - 1].s[0] == '[')) { espa = 1; continue; }
                t.s = a_copiar(p, ";", 1);
            }
            tok_agregar(p, t);
            continue;
        }
        tok_t *ant = p->n ? &p->tk[p->n - 1] : NULL;
        int ant_valor = ant && (ant->tipo == T_NUM || ant->tipo == T_STR || (ant->tipo == T_ID && !es_palabra_cierre(ant->s) && strcmp(ant->s, "if") && strcmp(ant->s, "while") && strcmp(ant->s, "for") && strcmp(ant->s, "then") && strcmp(ant->s, "do") && strcmp(ant->s, "case") && strcmp(ant->s, "select"))
                                || (ant->tipo == T_OP && (ant->s[0] == ')' || ant->s[0] == ']' || ant->s[0] == '\'' || ant->s[0] == '$' || (ant->s[0] == '.' && ant->s[1] == '\''))));
        if (isdigit((unsigned char)*c) || (*c == '.' && isdigit((unsigned char)c[1]))) {
            const char *q = c;
            while (isdigit((unsigned char)*q)) q++;
            if (*q == '.' && !(q[1] == '*' || q[1] == '/' || q[1] == '\\' || q[1] == '^' || q[1] == '\'')) { q++; while (isdigit((unsigned char)*q)) q++; }
            if ((*q == 'e' || *q == 'E' || *q == 'd' || *q == 'D') && (isdigit((unsigned char)q[1]) || ((q[1] == '+' || q[1] == '-') && isdigit((unsigned char)q[2])))) {
                q++; if (*q == '+' || *q == '-') q++;
                while (isdigit((unsigned char)*q)) q++;
            }
            char buf[80];
            size_t n = (size_t)(q - c);
            if (n >= sizeof buf) m_error(p->m, "línea %d: número demasiado largo", linea);
            memcpy(buf, c, n); buf[n] = 0;
            for (char *d = buf; *d; d++) if (*d == 'd' || *d == 'D') *d = 'e';
            t.tipo = T_NUM; t.num = strtod(buf, NULL);
            c = q;
        } else if (isalpha((unsigned char)*c) || *c == '_' || *c == '%' || (unsigned char)*c >= 0x80) {
            const char *q = c + 1;
            while (isalnum((unsigned char)*q) || *q == '_' || (unsigned char)*q >= 0x80) q++;
            if (*c == '%' && q == c + 1) { t.tipo = T_OP; t.s = a_copiar(p, "%", 1); c++; }
            else {
                t.tipo = T_ID; t.s = a_copiar(p, c, (size_t)(q - c));
                if (np > 0 && !strcmp(t.s, "end")) { t.tipo = T_OP; t.s = a_copiar(p, "$", 1); }
                c = q;
            }
        } else if (*c == '"' || (*c == '\'' && !(ant_valor && !(t.espa && np > 0 && pila[np - 1] == '[')))) {
            char d = *c++;
            char *b = malloc(strlen(c) + 2);
            size_t n = 0;
            if (!b) m_error(p->m, "memoria insuficiente");
            for (;;) {
                if (!*c || *c == '\n') { free(b); m_error(p->m, "línea %d: texto sin cerrar", linea); }
                if (*c == d) { if (c[1] == d) { b[n++] = d; c += 2; continue; } c++; break; }
                b[n++] = *c++;
            }
            t.tipo = T_STR; t.s = a_copiar(p, b, n);
            free(b);
        } else {
            static const char *dobles[] = { ".*", "./", ".\\", ".^", ".'", "==", "~=", "<>", "<=", ">=", "!=", "&&", "||", "**", NULL };
            int len = 1;
            for (int i = 0; dobles[i]; i++) if (c[0] == dobles[i][0] && c[1] == dobles[i][1]) { len = 2; break; }
            if (!strchr("+-*/\\^'()[],;:=<>&|~!$@.{}", *c)) m_error(p->m, "línea %d: carácter inesperado «%c»", linea, *c);
            t.tipo = T_OP;
            t.s = a_copiar(p, c, len);
            if (!strcmp(t.s, "**")) { t.s[1] = 0; t.s[0] = '^'; }
            else if (!strcmp(t.s, "&&") || !strcmp(t.s, "||")) t.s[1] = 0;
            else if (!strcmp(t.s, "!=")) t.s[0] = '~';
            else if (!strcmp(t.s, "!")) t.s[0] = '~';
            else if (!strcmp(t.s, "<>")) { t.s[0] = '~'; t.s[1] = '='; }
            c += len;
            char ch = t.s[0];
            if (ch == '(' || ch == '[' || ch == '{') { if (np < 63) pila[np++] = ch; }
            else if (ch == ')' || ch == ']' || ch == '}') { if (np > 0) np--; }
        }
        t.espd = *c == ' ' || *c == '\t' || *c == '\n' || *c == '\r' || !*c;
        tok_agregar(p, t);
    }
    tok_t fin = { 0 };
    fin.tipo = T_FIN; fin.linea = linea; fin.espa = 1; fin.espd = 1;
    tok_agregar(p, fin);
    p->n--;     /* el centinela queda en tk[n] */
}

/* ======================================================================= analizador sintáctico */

static tok_t *pk(analiz_t *p) { return &p->tk[p->pos]; }
static tok_t *pk2(analiz_t *p) { return p->pos + 1 <= p->n ? &p->tk[p->pos + 1] : &p->tk[p->n]; }
static int es_op(analiz_t *p, const char *s) { tok_t *t = pk(p); return t->tipo == T_OP && !strcmp(t->s, s); }
static int es_id(analiz_t *p, const char *s) { tok_t *t = pk(p); return t->tipo == T_ID && !strcmp(t->s, s); }

static nodo_t *nuevo_nodo(analiz_t *p, int tipo)
{
    nodo_t *n = a_alloc(p, sizeof(nodo_t));
    n->tipo = tipo;
    n->linea = pk(p)->linea;
    return n;
}

static void err_sint(analiz_t *p, const char *fmt, ...) __attribute__((noreturn, format(printf, 2, 3)));
static void err_sint(analiz_t *p, const char *fmt, ...)
{
    char b[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    m_error(p->m, "línea %d: %s", pk(p)->linea, b);
}

static void esperar_op(analiz_t *p, const char *s)
{
    if (!es_op(p, s)) {
        tok_t *t = pk(p);
        if (t->tipo == T_FIN) err_sint(p, "se esperaba «%s» y se acabó el texto", s);
        err_sint(p, "se esperaba «%s»", s);
    }
    p->pos++;
}

static nodo_t *p_expr(analiz_t *p);
static nodo_t *p_bloque(analiz_t *p);

static void agregar_hijo(analiz_t *p, nodo_t *n, nodo_t *h, int *cap)
{
    if (n->n == *cap) {
        int nc = *cap ? *cap * 2 : 4;
        nodo_t **nl = a_alloc(p, sizeof(nodo_t *) * nc);
        if (n->n) memcpy(nl, n->l, sizeof(nodo_t *) * n->n);
        n->l = nl; *cap = nc;
    }
    n->l[n->n++] = h;
}

static nodo_t *p_args_indice(analiz_t *p, nodo_t *base)
{
    /* ya se consumió '(' */
    nodo_t *n = nuevo_nodo(p, N_LLAM);
    n->a = base;
    int cap = 0, mat = p->mat;
    p->mat = 0;
    if (++p->prof > PROF_MAX) err_sint(p, "expresión demasiado anidada");
    while (pk(p)->tipo == T_NL) p->pos++;
    if (!es_op(p, ")")) {
        for (;;) {
            nodo_t *a;
            if (es_op(p, ":") && pk2(p)->tipo == T_OP && (pk2(p)->s[0] == ',' || pk2(p)->s[0] == ')')) { a = nuevo_nodo(p, N_DOSPUNTOS); p->pos++; }
            else a = p_expr(p);
            agregar_hijo(p, n, a, &cap);
            if (es_op(p, ",")) { p->pos++; continue; }
            break;
        }
    }
    esperar_op(p, ")");
    p->mat = mat;
    p->prof--;
    return n;
}

static nodo_t *p_matriz(analiz_t *p)
{
    nodo_t *m = nuevo_nodo(p, N_MATRIZ);
    int cap = 0, mat = p->mat;
    p->mat++;
    nodo_t *fila = NULL;
    int capf = 0;
    for (;;) {
        if (es_op(p, ";") || pk(p)->tipo == T_NL) {
            if (fila) { agregar_hijo(p, m, fila, &cap); fila = NULL; capf = 0; }
            p->pos++;
            continue;
        }
        if (es_op(p, "]")) { p->pos++; break; }
        if (pk(p)->tipo == T_FIN) err_sint(p, "falta «]»");
        if (es_op(p, ",")) { p->pos++; continue; }
        if (!fila) { fila = nuevo_nodo(p, N_FILA); capf = 0; }
        agregar_hijo(p, fila, p_expr(p), &capf);
    }
    if (fila) agregar_hijo(p, m, fila, &cap);
    p->mat = mat;
    return m;
}

static nodo_t *p_primario(analiz_t *p)
{
    tok_t *t = pk(p);
    if (t->tipo == T_NUM) { nodo_t *n = nuevo_nodo(p, N_NUM); n->num = t->num; p->pos++; return n; }
    if (t->tipo == T_STR) { nodo_t *n = nuevo_nodo(p, N_STR); n->s = t->s; p->pos++; return n; }
    if (t->tipo == T_ID) {
        if (es_palabra_cierre(t->s) || !strcmp(t->s, "then") || !strcmp(t->s, "do")) err_sint(p, "«%s» inesperado", t->s);
        nodo_t *n = nuevo_nodo(p, N_ID); n->s = t->s; p->pos++; return n;
    }
    if (t->tipo == T_OP) {
        if (t->s[0] == '(' ) {
            p->pos++;
            int mat = p->mat;
            p->mat = 0;
            if (++p->prof > PROF_MAX) err_sint(p, "expresión demasiado anidada");
            nodo_t *e = p_expr(p);
            p->prof--;
            esperar_op(p, ")");
            p->mat = mat;
            return e;
        }
        if (t->s[0] == '[' && !t->s[1]) { p->pos++; return p_matriz(p); }
        if (t->s[0] == '$') { nodo_t *n = nuevo_nodo(p, N_DOLAR); p->pos++; return n; }
    }
    if (t->tipo == T_FIN) err_sint(p, "la expresión está incompleta");
    err_sint(p, "símbolo inesperado «%s»", t->tipo == T_NL ? "salto de línea" : t->s ? t->s : "?");
}

static nodo_t *p_postfijo(analiz_t *p)
{
    nodo_t *e = p_primario(p);
    for (;;) {
        tok_t *t = pk(p);
        if (t->tipo != T_OP) break;
        if (t->s[0] == '(' && !t->s[1]) {
            if (p->mat && t->espa) break;
            p->pos++;
            e = p_args_indice(p, e);
        } else if (t->s[0] == '\'' ) { p->pos++; nodo_t *n = nuevo_nodo(p, N_TRANSP); n->op = '\''; n->a = e; e = n; }
        else if (t->s[0] == '.' && t->s[1] == '\'') { p->pos++; nodo_t *n = nuevo_nodo(p, N_TRANSP); n->op = '.'; n->a = e; e = n; }
        else break;
    }
    return e;
}

static nodo_t *p_unario(analiz_t *p);

static nodo_t *p_pot_operando(analiz_t *p)
{
    if (pk(p)->tipo == T_OP && (pk(p)->s[0] == '-' || pk(p)->s[0] == '+' || pk(p)->s[0] == '~') && !pk(p)->s[1]) {
        nodo_t *n = nuevo_nodo(p, N_UNA); n->op = pk(p)->s[0]; p->pos++;
        n->a = p_pot_operando(p);
        return n;
    }
    return p_postfijo(p);
}

static nodo_t *p_potencia(analiz_t *p)
{
    nodo_t *e = p_postfijo(p);
    while (pk(p)->tipo == T_OP && pk(p)->s[0] == '^' && !pk(p)->s[1]) {
        if (p->mat && pk(p)->espa && !pk(p)->espd) break;
        nodo_t *n = nuevo_nodo(p, N_BIN); n->op = '^'; p->pos++;
        n->a = e; n->b = p_pot_operando(p);
        e = n;
    }
    while (pk(p)->tipo == T_OP && pk(p)->s[0] == '.' && pk(p)->s[1] == '^') {
        nodo_t *n = nuevo_nodo(p, N_BIN); n->op = 'p'; p->pos++;     /* .^ */
        n->a = e; n->b = p_pot_operando(p);
        e = n;
        while (pk(p)->tipo == T_OP && pk(p)->s[0] == '^' && !pk(p)->s[1]) { nodo_t *q = nuevo_nodo(p, N_BIN); q->op = '^'; p->pos++; q->a = e; q->b = p_pot_operando(p); e = q; }
    }
    return e;
}

static nodo_t *p_unario(analiz_t *p)
{
    tok_t *t = pk(p);
    if (t->tipo == T_OP && (t->s[0] == '-' || t->s[0] == '+' || t->s[0] == '~') && !t->s[1]) {
        nodo_t *n = nuevo_nodo(p, N_UNA); n->op = t->s[0]; p->pos++;
        if (++p->prof > PROF_MAX) err_sint(p, "expresión demasiado anidada");
        n->a = p_unario(p);
        p->prof--;
        return n;
    }
    return p_potencia(p);
}

static int op_mul_en(tok_t *t)
{
    if (t->tipo != T_OP) return 0;
    if (!t->s[1]) return t->s[0] == '*' ? '*' : t->s[0] == '/' ? '/' : t->s[0] == '\\' ? '\\' : 0;
    if (t->s[0] == '.' && !t->s[2]) return t->s[1] == '*' ? 'm' : t->s[1] == '/' ? 'd' : t->s[1] == '\\' ? 'L' : 0;
    return 0;
}

static nodo_t *p_mul(analiz_t *p)
{
    nodo_t *e = p_unario(p);
    for (;;) {
        int op = op_mul_en(pk(p));
        if (!op) break;
        nodo_t *n = nuevo_nodo(p, N_BIN); n->op = op; p->pos++;
        n->a = e; n->b = p_unario(p);
        e = n;
    }
    return e;
}

static nodo_t *p_suma(analiz_t *p)
{
    nodo_t *e = p_mul(p);
    for (;;) {
        tok_t *t = pk(p);
        if (t->tipo != T_OP || t->s[1] || (t->s[0] != '+' && t->s[0] != '-')) break;
        if (p->mat && t->espa && !t->espd) break;          /* [1 -2]: dos elementos */
        nodo_t *n = nuevo_nodo(p, N_BIN); n->op = t->s[0]; p->pos++;
        n->a = e; n->b = p_mul(p);
        e = n;
    }
    return e;
}

static nodo_t *p_rango(analiz_t *p)
{
    nodo_t *e = p_suma(p);
    if (es_op(p, ":") && !(pk2(p)->tipo == T_OP && (pk2(p)->s[0] == ')' || pk2(p)->s[0] == ','))) {
        p->pos++;
        nodo_t *r = nuevo_nodo(p, N_RANGO);
        nodo_t *b = p_suma(p);
        if (es_op(p, ":")) { p->pos++; r->a = e; r->b = b; r->c = p_suma(p); }   /* a:paso:b */
        else { r->a = e; r->c = b; }
        return r;
    }
    return e;
}

static nodo_t *p_cmp(analiz_t *p)
{
    nodo_t *e = p_rango(p);
    for (;;) {
        tok_t *t = pk(p);
        int op = 0;
        if (t->tipo == T_OP) {
            if (!strcmp(t->s, "==")) op = 'e';
            else if (!strcmp(t->s, "~=")) op = 'n';
            else if (!strcmp(t->s, "<=")) op = 'l';
            else if (!strcmp(t->s, ">=")) op = 'g';
            else if (!strcmp(t->s, "<")) op = '<';
            else if (!strcmp(t->s, ">")) op = '>';
        }
        if (!op) break;
        nodo_t *n = nuevo_nodo(p, N_BIN); n->op = op; p->pos++;
        n->a = e; n->b = p_rango(p);
        e = n;
    }
    return e;
}

static nodo_t *p_y(analiz_t *p)
{
    nodo_t *e = p_cmp(p);
    while (es_op(p, "&") && !(p->mat && pk(p)->espa && !pk(p)->espd)) {
        nodo_t *n = nuevo_nodo(p, N_BIN); n->op = '&'; p->pos++;
        n->a = e; n->b = p_cmp(p); e = n;
    }
    return e;
}

static nodo_t *p_expr(analiz_t *p)
{
    nodo_t *e = p_y(p);
    while (es_op(p, "|")) {
        nodo_t *n = nuevo_nodo(p, N_BIN); n->op = '|'; p->pos++;
        n->a = e; n->b = p_y(p); e = n;
    }
    return e;
}

/* ---- sentencias ---- */

static void saltar_separadores(analiz_t *p)
{
    while (pk(p)->tipo == T_NL || es_op(p, ";") || es_op(p, ",")) p->pos++;
}

static int es_fin_bloque(analiz_t *p)
{
    tok_t *t = pk(p);
    return t->tipo == T_FIN || (t->tipo == T_ID && es_palabra_cierre(t->s));
}

/* Fin de sentencia: devuelve 1 si hay que mostrar el resultado (no acabó en ;). */
static int p_fin_sentencia(analiz_t *p)
{
    tok_t *t = pk(p);
    if (t->tipo == T_OP && t->s[0] == ';') { p->pos++; return 0; }
    if (t->tipo == T_OP && t->s[0] == ',') { p->pos++; return 1; }
    if (t->tipo == T_NL) { p->pos++; return 1; }
    if (t->tipo == T_FIN || es_fin_bloque(p)) return 1;
    err_sint(p, "después de la orden hay algo inesperado: «%s»", t->s ? t->s : "?");
}

static int es_asignacion(analiz_t *p)
{
    tok_t *t = pk(p);
    return t->tipo == T_OP && t->s[0] == '=' && !t->s[1];
}

static int es_comando_texto(const char *s)
{
    static const char *l[] = { "help", "ayuda", "clear", "format", "clc", "exec", "who", "funcprot", "mode", "lines", "hold", "xdel", "clf", "grid", NULL };
    for (int i = 0; l[i]; i++) if (!strcmp(s, l[i])) return 1;
    return 0;
}

static nodo_t *p_sentencia(analiz_t *p);

static nodo_t *p_bloque(analiz_t *p)
{
    nodo_t *b = nuevo_nodo(p, S_BLOQUE);
    int cap = 0;
    if (++p->prof > PROF_MAX) err_sint(p, "bloques demasiado anidados");
    for (;;) {
        saltar_separadores(p);
        if (es_fin_bloque(p)) break;
        agregar_hijo(p, b, p_sentencia(p), &cap);
    }
    p->prof--;
    return b;
}

static void cerrar_bloque(analiz_t *p, const char *que)
{
    if (es_id(p, "end") || (!strcmp(que, "function") && es_id(p, "endfunction"))) { p->pos++; return; }
    if (pk(p)->tipo == T_FIN) err_sint(p, "falta «end» para cerrar el bloque «%s»", que);
    err_sint(p, "se esperaba «end» (cierra «%s»)", que);
}

static nodo_t *p_funcion(analiz_t *p)
{
    nodo_t *f = nuevo_nodo(p, S_FUNC);
    char **ps = a_alloc(p, sizeof(char *) * 40);
    int np = 0, ns = 0;
    char *salidas[16];
    p->pos++;
    if (es_op(p, "[")) {
        p->pos++;
        while (!es_op(p, "]")) {
            if (pk(p)->tipo == T_ID && ns < 16) salidas[ns++] = pk(p)->s;
            else if (!es_op(p, ",")) err_sint(p, "salidas de la función mal escritas");
            p->pos++;
        }
        p->pos++;
        esperar_op(p, "=");
    } else if (pk(p)->tipo == T_ID && pk2(p)->tipo == T_OP && pk2(p)->s[0] == '=') {
        salidas[ns++] = pk(p)->s; p->pos += 2;
    }
    if (pk(p)->tipo != T_ID) err_sint(p, "falta el nombre de la función");
    f->s = pk(p)->s; p->pos++;
    if (es_op(p, "(")) {
        p->pos++;
        while (!es_op(p, ")")) {
            if (pk(p)->tipo == T_ID && np < 16) ps[np++] = pk(p)->s;
            else if (!es_op(p, ",")) err_sint(p, "parámetros de la función mal escritos");
            p->pos++;
        }
        p->pos++;
    }
    for (int i = 0; i < ns; i++) ps[np + i] = salidas[i];
    f->nombres = ps; f->np = np; f->ns = ns;
    f->a = p_bloque(p);
    cerrar_bloque(p, "function");
    return f;
}

static nodo_t *p_sentencia(analiz_t *p)
{
    tok_t *t = pk(p);
    int linea = t->linea;
    if (t->tipo == T_ID) {
        if (!strcmp(t->s, "if")) {
            nodo_t *n = nuevo_nodo(p, S_IF);
            int cap = 0;
            p->pos++;
            for (;;) {
                nodo_t *c = p_expr(p);
                if (es_id(p, "then")) p->pos++;
                saltar_separadores(p);
                nodo_t *b = p_bloque(p);
                agregar_hijo(p, n, c, &cap); agregar_hijo(p, n, b, &cap);
                if (es_id(p, "elseif")) { p->pos++; continue; }
                if (es_id(p, "else")) {
                    p->pos++;
                    if (es_id(p, "if")) { /* «else if» se trata como else con otro if dentro: se deja al bloque */ }
                    n->c = p_bloque(p);
                }
                break;
            }
            cerrar_bloque(p, "if");
            n->linea = linea;
            return n;
        }
        if (!strcmp(t->s, "for")) {
            nodo_t *n = nuevo_nodo(p, S_FOR);
            p->pos++;
            int par = es_op(p, "(");
            if (par) p->pos++;
            if (pk(p)->tipo != T_ID) err_sint(p, "falta la variable del for");
            n->s = pk(p)->s; p->pos++;
            esperar_op(p, "=");
            n->a = p_expr(p);
            if (par) esperar_op(p, ")");
            if (es_id(p, "do")) p->pos++;
            n->b = p_bloque(p);
            cerrar_bloque(p, "for");
            n->linea = linea;
            return n;
        }
        if (!strcmp(t->s, "while")) {
            nodo_t *n = nuevo_nodo(p, S_WHILE);
            p->pos++;
            n->a = p_expr(p);
            if (es_id(p, "do") || es_id(p, "then")) p->pos++;
            n->b = p_bloque(p);
            cerrar_bloque(p, "while");
            n->linea = linea;
            return n;
        }
        if (!strcmp(t->s, "select")) {
            nodo_t *n = nuevo_nodo(p, S_SELECT);
            int cap = 0;
            p->pos++;
            n->a = p_expr(p);
            saltar_separadores(p);
            while (es_id(p, "case")) {
                p->pos++;
                nodo_t *v = p_expr(p);
                if (es_id(p, "then")) p->pos++;
                nodo_t *b = p_bloque(p);
                agregar_hijo(p, n, v, &cap); agregar_hijo(p, n, b, &cap);
            }
            if (es_id(p, "else")) { p->pos++; n->c = p_bloque(p); }
            cerrar_bloque(p, "select");
            return n;
        }
        if (!strcmp(t->s, "function")) return p_funcion(p);
        if (!strcmp(t->s, "break")) { nodo_t *n = nuevo_nodo(p, S_BREAK); p->pos++; return n; }
        if (!strcmp(t->s, "continue")) { nodo_t *n = nuevo_nodo(p, S_CONT); p->pos++; return n; }
        if (!strcmp(t->s, "return")) { nodo_t *n = nuevo_nodo(p, S_RETURN); p->pos++; return n; }
        /* orden con texto sin paréntesis: help sin, format long, clear x */
        if (es_comando_texto(t->s) && (pk2(p)->tipo == T_ID || pk2(p)->tipo == T_NUM) && pk2(p)->espa) {
            nodo_t *n = nuevo_nodo(p, S_EXPR), *ll = nuevo_nodo(p, N_LLAM), *id = nuevo_nodo(p, N_ID);
            int cap = 0;
            id->s = t->s; ll->a = id; p->pos++;
            while ((pk(p)->tipo == T_ID || pk(p)->tipo == T_NUM) && !es_palabra_cierre(pk(p)->s ? pk(p)->s : "")) {
                nodo_t *s = nuevo_nodo(p, N_STR);
                if (pk(p)->tipo == T_ID) s->s = pk(p)->s;
                else { char b[40]; snprintf(b, sizeof b, "%g", pk(p)->num); s->s = a_copiar(p, b, strlen(b)); }
                agregar_hijo(p, ll, s, &cap);
                p->pos++;
            }
            n->a = ll;
            n->mostrar = p_fin_sentencia(p);
            return n;
        }
    }
    /* asignación múltiple [a, b] = ... */
    if (t->tipo == T_OP && t->s[0] == '[' && !t->s[1]) {
        int i = p->pos + 1, ok = 1;
        while (p->tk[i].tipo != T_FIN && !(p->tk[i].tipo == T_OP && p->tk[i].s[0] == ']')) {
            if (!(p->tk[i].tipo == T_ID || (p->tk[i].tipo == T_OP && (p->tk[i].s[0] == ',' || p->tk[i].s[0] == '~')))) { ok = 0; break; }
            i++;
        }
        if (ok && p->tk[i].tipo == T_OP && p->tk[i + 1].tipo == T_OP && p->tk[i + 1].s[0] == '=' && !p->tk[i + 1].s[1]) {
            nodo_t *n = nuevo_nodo(p, S_ASIG);
            int cap = 0;
            p->pos++;
            while (!es_op(p, "]")) {
                if (pk(p)->tipo == T_ID) { nodo_t *id = nuevo_nodo(p, N_ID); id->s = pk(p)->s; agregar_hijo(p, n, id, &cap); }
                else if (es_op(p, "~")) { nodo_t *id = nuevo_nodo(p, N_ID); id->s = a_copiar(p, "~", 1); agregar_hijo(p, n, id, &cap); }
                p->pos++;
            }
            p->pos++;
            esperar_op(p, "=");
            n->a = p_expr(p);
            n->mostrar = p_fin_sentencia(p);
            return n;
        }
    }
    if (t->tipo == T_ID) {
        int ini = p->pos;
        nodo_t *lv = p_postfijo(p);
        if (es_asignacion(p) && (lv->tipo == N_ID || (lv->tipo == N_LLAM && lv->a->tipo == N_ID))) {
            nodo_t *n = nuevo_nodo(p, S_ASIG);
            int cap = 0;
            p->pos++;
            agregar_hijo(p, n, lv, &cap);
            n->a = p_expr(p);
            n->mostrar = p_fin_sentencia(p);
            return n;
        }
        p->pos = ini;
    }
    nodo_t *n = nuevo_nodo(p, S_EXPR);
    n->a = p_expr(p);
    n->mostrar = p_fin_sentencia(p);
    return n;
}

static nodo_t *analizar_texto(analiz_t *p, motor_t *m, const char *texto)
{
    memset(p, 0, sizeof *p);
    p->m = m;
    lexar(p, texto);
    nodo_t *b = p_bloque(p);
    if (pk(p)->tipo != T_FIN) err_sint(p, "«%s» sobra (no hay un bloque abierto)", pk(p)->s ? pk(p)->s : "?");
    return b;
}

/* ¿Faltan cierres? Cuenta los bloques abiertos sin tocar el motor (los errores del léxico no cuentan como «incompleto»). */
int motor_incompleto(const char *texto)
{
    int prof = 0, pare = 0;
    const char *c = texto;
    int ant_valor = 0, linea_ini = 1;
    while (*c) {
        if (*c == '/' && c[1] == '/') { while (*c && *c != '\n') c++; continue; }
        if (*c == '"' || (*c == '\'' && !ant_valor)) {
            char d = *c++;
            while (*c && *c != '\n') { if (*c == d) { if (c[1] == d) c += 2; else { c++; break; } } else c++; }
            ant_valor = 1;
            continue;
        }
        if (isalpha((unsigned char)*c) || *c == '_' || *c == '%') {
            const char *q = c + 1;
            while (isalnum((unsigned char)*q) || *q == '_') q++;
            size_t n = (size_t)(q - c);
            char b[16] = { 0 };
            if (n < sizeof b) memcpy(b, c, n);
            if (pare == 0) {
                if (!strcmp(b, "if") || !strcmp(b, "for") || !strcmp(b, "while") || !strcmp(b, "function") || !strcmp(b, "select")) prof++;
                else if (!strcmp(b, "end") || !strcmp(b, "endfunction")) prof--;
            }
            ant_valor = 1; c = q; continue;
        }
        if (*c == '(' || *c == '[') pare++;
        else if (*c == ')' || *c == ']') { if (pare > 0) pare--; }
        ant_valor = isalnum((unsigned char)*c) || *c == ')' || *c == ']' || *c == '\'' || *c == '$' || *c == '.';
        if (*c == '.' && c[1] == '.' && c[2] == '.') { const char *q = c; while (*q && *q != '\n') q++; if (!*q || !q[1]) return 1; }
        c++;
    }
    (void)linea_ini;
    return prof > 0 || pare > 0;
}

/* ======================================================================= variables y funciones */

static ambito_t *amb_actual(motor_t *m) { return &m->ambitos[m->nambitos - 1]; }

static valor_t *heap_copiar(const valor_t *o)
{
    size_t n = (size_t)o->f * o->c;
    size_t tam = sizeof(valor_t) + 16 + (o->tipo == V_MAT ? n * sizeof(double) * (o->im ? 2 : 1) : strlen(o->txt) + 1);
    valor_t *v = malloc(tam);
    if (!v) return NULL;
    *v = *o;
    char *base = (char *)(((size_t)(v + 1) + 7) & ~(size_t)7);
    if (o->tipo == V_MAT) {
        v->re = (double *)base; memcpy(v->re, o->re, sizeof(double) * n);
        if (o->im) { v->im = v->re + n; memcpy(v->im, o->im, sizeof(double) * n); } else v->im = NULL;
        v->txt = NULL;
    } else { v->txt = base; strcpy(v->txt, o->txt); v->re = v->im = NULL; }
    return v;
}

static var_t *amb_buscar(ambito_t *a, const char *nombre)
{
    for (int i = 0; i < a->n; i++) if (!strcmp(a->vars[i].nombre, nombre)) return &a->vars[i];
    return NULL;
}

valor_t *var_buscar(motor_t *m, const char *nombre)
{
    var_t *v = amb_buscar(amb_actual(m), nombre);
    if (!v && m->nambitos > 1) v = amb_buscar(&m->ambitos[0], nombre);
    return v ? v->v : NULL;
}

void var_poner(motor_t *m, const char *nombre, const valor_t *v)
{
    ambito_t *a = amb_actual(m);
    var_t *x = amb_buscar(a, nombre);
    valor_t *c = heap_copiar(v);
    if (!c) m_error(m, "memoria insuficiente");
    if (x) { free(x->v); x->v = c; return; }
    if (a->n == a->cap) {
        int nc = a->cap ? a->cap * 2 : 16;
        var_t *nv = realloc(a->vars, sizeof(var_t) * nc);
        if (!nv) { free(c); m_error(m, "memoria insuficiente"); }
        a->vars = nv; a->cap = nc;
    }
    snprintf(a->vars[a->n].nombre, sizeof a->vars[a->n].nombre, "%s", nombre);
    a->vars[a->n].v = c;
    a->n++;
}

static void var_quitar(motor_t *m, const char *nombre)
{
    ambito_t *a = amb_actual(m);
    for (int i = 0; i < a->n; i++)
        if (!strcmp(a->vars[i].nombre, nombre)) { free(a->vars[i].v); a->vars[i] = a->vars[--a->n]; return; }
}

static void amb_vaciar(ambito_t *a)
{
    for (int i = 0; i < a->n; i++) free(a->vars[i].v);
    free(a->vars);
    memset(a, 0, sizeof *a);
}

static void amb_empujar(motor_t *m)
{
    if (m->nambitos == m->cap_ambitos) {
        int nc = m->cap_ambitos ? m->cap_ambitos * 2 : 8;
        ambito_t *na = realloc(m->ambitos, sizeof(ambito_t) * nc);
        if (!na) m_error(m, "memoria insuficiente");
        m->ambitos = na; m->cap_ambitos = nc;
    }
    memset(&m->ambitos[m->nambitos++], 0, sizeof(ambito_t));
}

static void amb_sacar(motor_t *m) { amb_vaciar(&m->ambitos[--m->nambitos]); }

static ufun_t *ufun_buscar(motor_t *m, const char *nombre)
{
    for (int i = 0; i < m->nufuns; i++) if (!strcmp(m->ufuns[i].nombre, nombre)) return &m->ufuns[i];
    return NULL;
}

static const builtin_t *builtin_buscar(const char *nombre)
{
    for (int i = 0; i < motor_n_builtins; i++) if (!strcmp(motor_builtins[i].nombre, nombre)) return &motor_builtins[i];
    return NULL;
}

int funcion_existe(motor_t *m, const char *nombre) { return ufun_buscar(m, nombre) || builtin_buscar(nombre); }

/* copia profunda de un nodo a un pool propio (las funciones definidas por la persona sobreviven a la orden que las creó) */
static nodo_t *ast_copiar(motor_t *m, apool_t **pp, const nodo_t *o)
{
    if (!o) return NULL;
    nodo_t *n = pool_alloc(m, pp, sizeof(nodo_t));
    *n = *o;
    if (o->s) { size_t l = strlen(o->s) + 1; n->s = pool_alloc(m, pp, l); memcpy(n->s, o->s, l); }
    n->a = ast_copiar(m, pp, o->a); n->b = ast_copiar(m, pp, o->b); n->c = ast_copiar(m, pp, o->c);
    if (o->l) {
        n->l = pool_alloc(m, pp, sizeof(nodo_t *) * (o->n ? o->n : 1));
        for (int i = 0; i < o->n; i++) n->l[i] = ast_copiar(m, pp, o->l[i]);
    }
    if (o->nombres) {
        int k = o->np + o->ns;
        n->nombres = pool_alloc(m, pp, sizeof(char *) * (k + 1));
        for (int i = 0; i < k; i++) { size_t l = strlen(o->nombres[i]) + 1; n->nombres[i] = pool_alloc(m, pp, l); memcpy(n->nombres[i], o->nombres[i], l); }
    }
    return n;
}

static void definir_funcion(motor_t *m, const nodo_t *f)
{
    ufun_t *u = ufun_buscar(m, f->s);
    if (!u) {
        if (m->nufuns == m->cap_ufuns) {
            int nc = m->cap_ufuns ? m->cap_ufuns * 2 : 16;
            ufun_t *nu = realloc(m->ufuns, sizeof(ufun_t) * nc);
            if (!nu) m_error(m, "memoria insuficiente");
            m->ufuns = nu; m->cap_ufuns = nc;
        }
        u = &m->ufuns[m->nufuns++];
        memset(u, 0, sizeof *u);
        snprintf(u->nombre, sizeof u->nombre, "%s", f->s);
    } else pool_liberar(&u->pool);
    u->def = ast_copiar(m, &u->pool, f);
}

/* ======================================================================= aritmética */

typedef struct { double r, i; } c_t;
static c_t c_mk(double r, double i) { c_t z = { r, i }; return z; }
static c_t c_mul(c_t a, c_t b) { return c_mk(a.r * b.r - a.i * b.i, a.r * b.i + a.i * b.r); }
static c_t c_div(c_t a, c_t b)
{
    if (b.i == 0) return c_mk(a.r / b.r, a.i / b.r);
    double d = b.r * b.r + b.i * b.i;
    return c_mk((a.r * b.r + a.i * b.i) / d, (a.i * b.r - a.r * b.i) / d);
}
static c_t c_exp(c_t a) { double e = exp(a.r); return c_mk(e * cos(a.i), e * sin(a.i)); }
static c_t c_log(c_t a) { return c_mk(log(hypot(a.r, a.i)), atan2(a.i, a.r)); }
static c_t c_pot(c_t a, c_t b)
{
    if (a.r == 0 && a.i == 0) return (b.r == 0 && b.i == 0) ? c_mk(1, 0) : c_mk(0, 0);
    if (a.i == 0 && b.i == 0 && (a.r >= 0 || b.r == floor(b.r))) return c_mk(pow(a.r, b.r), 0);
    if (b.i == 0 && b.r == floor(b.r) && fabs(b.r) <= 64) {      /* potencia entera por multiplicación: exacta para 1i^2 */
        c_t r = c_mk(1, 0), base = a;
        long e = (long)fabs(b.r);
        while (e) { if (e & 1) r = c_mul(r, base); base = c_mul(base, base); e >>= 1; }
        return b.r < 0 ? c_div(c_mk(1, 0), r) : r;
    }
    return c_exp(c_mul(b, c_log(a)));
}

static c_t el(const valor_t *v, int k) { return c_mk(v->re[k], v->im ? v->im[k] : 0); }

static int op_es_cmp(int op) { return op == 'e' || op == 'n' || op == 'l' || op == 'g' || op == '<' || op == '>'; }

static void dims_incompat(motor_t *m, int op, const valor_t *a, const valor_t *b)
{
    const char *nom = op == 'm' ? ".*" : op == 'd' ? "./" : op == 'p' ? ".^" : op == 'e' ? "==" : op == 'n' ? "~=" : op == 'l' ? "<=" : op == 'g' ? ">=" : NULL;
    char s[4] = { (char)op, 0, 0, 0 };
    m_error(m, "dimensiones incompatibles en «%s»: %s y %s", nom ? nom : s, v_dim(m, a), v_dim(m, b));
}

/* operación elemento a elemento con difusión de escalares */
static valor_t *op_elemental(motor_t *m, int op, valor_t *a, valor_t *b)
{
    int na = N_(a), nb = N_(b);
    int f, c;
    if (na == 1 && nb != 1) { f = b->f; c = b->c; }
    else if (nb == 1) { f = a->f; c = a->c; }
    else if (a->f == b->f && a->c == b->c) { f = a->f; c = a->c; }
    else { dims_incompat(m, op, a, b); f = c = 0; }
    int n = f * c;
    int cplx = a->im || b->im;
    int cmp = op_es_cmp(op) || op == '&' || op == '|';
    if (cmp && !(op == 'e' || op == 'n')) cplx = 0;
    int crea_im = cplx && !cmp;
    if (op == 'p' && !cplx) {      /* base negativa con exponente fraccionario: el resultado es complejo */
        for (int k = 0; k < n && !crea_im; k++) { double x = a->re[na == 1 ? 0 : k], y = b->re[nb == 1 ? 0 : k]; if (x < 0 && y != floor(y)) crea_im = 1; }
    }
    valor_t *r = v_mat(m, f, c, crea_im);
    for (int k = 0; k < n; k++) {
        int ia = na == 1 ? 0 : k, ib = nb == 1 ? 0 : k;
        if (!cplx) {
            double x = a->re[ia], y = b->re[ib], z = 0;
            switch (op) {
            case '+': z = x + y; break;
            case '-': z = x - y; break;
            case 'm': z = x * y; break;
            case 'd': z = x / y; break;
            case 'L': z = y / x; break;
            case 'l': z = x <= y; break;
            case 'p': {
                if (x < 0 && y != floor(y)) { c_t q = c_pot(c_mk(x, 0), c_mk(y, 0)); z = q.r; r->im[k] = q.i; }
                else z = pow(x, y);
                break;
            }
            case 'e': z = x == y; break;
            case 'n': z = x != y; break;
            case '<': z = x < y; break;
            case '>': z = x > y; break;
            case 'g': z = x >= y; break;
            case '&': z = (x != 0) && (y != 0); break;
            case '|': z = (x != 0) || (y != 0); break;
            default: z = 0;
            }
            r->re[k] = z;
        } else {
            c_t x = el(a, ia), y = el(b, ib), z = { 0, 0 };
            switch (op) {
            case '+': z = c_mk(x.r + y.r, x.i + y.i); break;
            case '-': z = c_mk(x.r - y.r, x.i - y.i); break;
            case 'm': z = c_mul(x, y); break;
            case 'd': z = c_div(x, y); break;
            case 'L': z = c_div(y, x); break;
            case 'p': z = c_pot(x, y); break;
            case 'e': z = c_mk(x.r == y.r && x.i == y.i, 0); break;
            case 'n': z = c_mk(x.r != y.r || x.i != y.i, 0); break;
            default: break;
            }
            r->re[k] = z.r;
            if (r->im) r->im[k] = z.i;
        }
    }
    if (cmp) r->es_bool = 1;
    v_simplificar(r);
    return r;
}

valor_t *v_transp(motor_t *m, valor_t *a, int conj)
{
    if (a->tipo != V_MAT) return a;
    valor_t *r = v_mat(m, a->c, a->f, a->im != NULL);
    for (int i = 0; i < a->f; i++) for (int j = 0; j < a->c; j++) {
        r->re[j + i * a->c] = a->re[i + j * a->f];
        if (a->im) r->im[j + i * a->c] = conj ? -a->im[i + j * a->f] : a->im[i + j * a->f];
    }
    r->es_bool = a->es_bool;
    return r;
}

valor_t *op_matmul(motor_t *m, valor_t *a, valor_t *b)
{
    if (N_(a) == 1 || N_(b) == 1) return op_elemental(m, 'm', a, b);
    if (a->c != b->f) m_error(m, "dimensiones incompatibles en «*»: %s y %s", v_dim(m, a), v_dim(m, b));
    int cplx = a->im || b->im;
    valor_t *r = v_mat(m, a->f, b->c, cplx);
    for (int i = 0; i < a->f; i++) for (int j = 0; j < b->c; j++) {
        double sr = 0, si = 0;
        for (int k = 0; k < a->c; k++) {
            c_t x = el(a, i + k * a->f), y = el(b, k + j * b->f);
            sr += x.r * y.r - x.i * y.i; si += x.r * y.i + x.i * y.r;
        }
        r->re[i + j * r->f] = sr;
        if (cplx) r->im[i + j * r->f] = si;
    }
    v_simplificar(r);
    return r;
}

/* A \ B: resuelve (cuadrada) o ajusta por mínimos cuadrados (rectangular) */
static valor_t *op_ldiv(motor_t *m, valor_t *a, valor_t *b)
{
    if (N_(a) == 1) return op_elemental(m, 'd', b, a);
    v_exigir_real(m, a, "A\\b"); v_exigir_real(m, b, "A\\b");
    if (a->f != b->f) m_error(m, "dimensiones incompatibles en «\\»: %s y %s", v_dim(m, a), v_dim(m, b));
    double *A = v_a_filas(m, a), *B = v_a_filas(m, b);
    double *X = m_alloc(m, sizeof(double) * (a->c * b->c + 1));
    if (a->f == a->c) {
        int r = num_resolver(A, a->f, B, b->c, X);
        if (r == NUM_SINGULAR) m_error(m, "la matriz es singular: no hay una única solución (usa rank o pinv para analizarla)");
        if (r != NUM_OK) m_error(m, "A\\b: no se pudo resolver");
        /* aviso de mal condicionamiento: pivotes muy desiguales */
        double *lu = m_alloc(m, sizeof(double) * a->f * a->f);
        int *piv = m_alloc(m, sizeof(int) * a->f);
        memcpy(lu, A, sizeof(double) * a->f * a->f);
        if (num_lu(lu, a->f, piv, NULL) == NUM_OK) {
            double mn = 1e300, mx = 0;
            for (int i = 0; i < a->f; i++) { double d = fabs(lu[i * a->f + i]); if (d < mn) mn = d; if (d > mx) mx = d; }
            if (mx > 0 && mn / mx < 1e-14) m_emitir(m, "aviso: la matriz está casi singular; el resultado puede ser inexacto\n");
        }
    } else if (num_cuadrados_minimos(A, a->f, a->c, B, b->c, X) != NUM_OK) m_error(m, "A\\b: no se pudo ajustar");
    return v_desde_filas(m, X, a->c, b->c);
}

static valor_t *op_rdiv(motor_t *m, valor_t *a, valor_t *b)
{
    if (N_(b) == 1) return op_elemental(m, 'd', a, b);
    /* A / B = (B' \ A')' */
    if (a->c != b->c) m_error(m, "dimensiones incompatibles en «/»: %s y %s", v_dim(m, a), v_dim(m, b));
    return v_transp(m, op_ldiv(m, v_transp(m, b, 0), v_transp(m, a, 0)), 0);
}

static valor_t *op_pot(motor_t *m, valor_t *a, valor_t *b)
{
    if (N_(a) == 1 && N_(b) == 1) return op_elemental(m, 'p', a, b);
    if (N_(b) == 1 && a->f == a->c) {
        v_exigir_real(m, b, "^");
        double e = b->re[0];
        if (e != floor(e)) m_error(m, "«^»: la potencia de una matriz debe ser un entero");
        valor_t *base = a;
        if (e < 0) {
            v_exigir_real(m, a, "^");
            double *inv = m_alloc(m, sizeof(double) * a->f * a->f);
            if (num_inversa(v_a_filas(m, a), a->f, inv) != NUM_OK) m_error(m, "la matriz es singular: no tiene inversa");
            base = v_desde_filas(m, inv, a->f, a->f);
            e = -e;
        }
        valor_t *r = v_mat(m, a->f, a->f, 0);
        for (int i = 0; i < a->f; i++) r->re[i + i * a->f] = 1;
        long k = (long)e;
        while (k) { if (k & 1) r = op_matmul(m, r, base); base = op_matmul(m, base, base); k >>= 1; }
        return r;
    }
    m_error(m, "«^»: la base debe ser cuadrada y el exponente un entero (usa .^ para elemento a elemento)");
}

valor_t *op_binaria(motor_t *m, int op, valor_t *a, valor_t *b)
{
    if (a->tipo == V_STR && b->tipo == V_STR && op == '+') {
        valor_t *r = v_nuevo(m, V_STR, 1, 1, 0, strlen(a->txt) + strlen(b->txt) + 1);
        strcpy(r->txt, a->txt); strcat(r->txt, b->txt);
        return r;
    }
    if (a->tipo == V_STR && b->tipo == V_STR && (op == 'e' || op == 'n')) return v_bool(m, (strcmp(a->txt, b->txt) == 0) == (op == 'e'));
    if (a->tipo != V_MAT || b->tipo != V_MAT) m_error(m, "operación no válida entre %s y %s", a->tipo == V_MAT ? "número" : "texto", b->tipo == V_MAT ? "número" : "texto");
    switch (op) {
    case '*': return op_matmul(m, a, b);
    case '/': return op_rdiv(m, a, b);
    case '\\': return op_ldiv(m, a, b);
    case '^': return op_pot(m, a, b);
    case '+': case '-': case 'm': case 'd': case 'L': case 'p':
    default: return op_elemental(m, op, a, b);
    }
}

static valor_t *op_unaria(motor_t *m, int op, valor_t *a)
{
    if (a->tipo != V_MAT) m_error(m, "operación no válida sobre un texto");
    if (op == '+') return a;
    valor_t *r = v_mat(m, a->f, a->c, a->im != NULL && op == '-');
    for (int k = 0; k < N_(a); k++) {
        if (op == '-') { r->re[k] = -a->re[k]; if (a->im) r->im[k] = -a->im[k]; }
        else r->re[k] = (a->re[k] == 0 && (!a->im || a->im[k] == 0));
    }
    if (op == '~') r->es_bool = 1;
    return r;
}

/* ======================================================================= rangos y concatenación */

static valor_t *hacer_rango(motor_t *m, double a, double paso, double b)
{
    if (paso == 0 || a != a || b != b || paso != paso) return v_mat(m, 1, 0, 0);
    double nd = floor((b - a) / paso * (1 + 1e-14) + 1e-10);
    if (nd < 0) return v_mat(m, 1, 0, 0);
    if (nd + 1 > MAX_ELEM) m_error(m, "rango demasiado grande (%.0f elementos)", nd + 1);
    int n = (int)nd + 1;
    valor_t *r = v_mat(m, 1, n, 0);
    for (int i = 0; i < n; i++) r->re[i] = a + i * paso;
    return r;
}

static int es_vacio(const valor_t *v) { return v->tipo == V_MAT && (v->f == 0 || v->c == 0); }

static valor_t *concat_h(motor_t *m, valor_t **v, int n)
{
    int f = -1, c = 0, cplx = 0, bo = 1, cnt = 0;
    for (int i = 0; i < n; i++) {
        if (es_vacio(v[i])) continue;
        if (f < 0) f = v[i]->f;
        else if (v[i]->f != f) m_error(m, "dimensiones incompatibles al concatenar en horizontal: %d filas y %d filas", f, v[i]->f);
        c += v[i]->c; cplx |= v[i]->im != NULL; bo &= v[i]->es_bool; cnt++;
    }
    if (cnt == 0) return v_vacio(m);
    if (cnt == 1) for (int i = 0; i < n; i++) if (!es_vacio(v[i])) return v[i];
    valor_t *r = v_mat(m, f, c, cplx);
    int col = 0;
    for (int i = 0; i < n; i++) {
        if (es_vacio(v[i])) continue;
        memcpy(r->re + col * f, v[i]->re, sizeof(double) * N_(v[i]));
        if (v[i]->im) memcpy(r->im + col * f, v[i]->im, sizeof(double) * N_(v[i]));
        col += v[i]->c;
    }
    r->es_bool = bo;
    return r;
}

static valor_t *concat_v(motor_t *m, valor_t **v, int n)
{
    int f = 0, c = -1, cplx = 0, bo = 1, cnt = 0;
    for (int i = 0; i < n; i++) {
        if (es_vacio(v[i])) continue;
        if (c < 0) c = v[i]->c;
        else if (v[i]->c != c) m_error(m, "dimensiones incompatibles al concatenar en vertical: %d columnas y %d columnas", c, v[i]->c);
        f += v[i]->f; cplx |= v[i]->im != NULL; bo &= v[i]->es_bool; cnt++;
    }
    if (cnt == 0) return v_vacio(m);
    if (cnt == 1) for (int i = 0; i < n; i++) if (!es_vacio(v[i])) return v[i];
    valor_t *r = v_mat(m, f, c, cplx);
    int fila = 0;
    for (int i = 0; i < n; i++) {
        if (es_vacio(v[i])) continue;
        for (int j = 0; j < c; j++) {
            memcpy(r->re + fila + j * f, v[i]->re + j * v[i]->f, sizeof(double) * v[i]->f);
            if (v[i]->im) memcpy(r->im + fila + j * f, v[i]->im + j * v[i]->f, sizeof(double) * v[i]->f);
        }
        fila += v[i]->f;
    }
    r->es_bool = bo;
    return r;
}

/* ======================================================================= índices */

typedef struct { int n; int *p; int todo; int f, c; int mascara; } sel_t;

static valor_t *eval(motor_t *m, nodo_t *n);

static sel_t selector(motor_t *m, nodo_t *arg, int dim, const char *quien)
{
    sel_t s = { 0, NULL, 0, 0, 0, 0 };
    if (arg->tipo == N_DOSPUNTOS) {
        s.todo = 1; s.n = dim; s.f = dim; s.c = 1;
        s.p = m_alloc(m, sizeof(int) * (dim + 1));
        for (int i = 0; i < dim; i++) s.p[i] = i;
        return s;
    }
    double ant = m->dolar;
    m->dolar = dim;
    m->en_indice++;
    valor_t *v = eval(m, arg);
    m->en_indice--;
    m->dolar = ant;
    if (v->tipo != V_MAT) m_error(m, "%s: un índice debe ser numérico", quien);
    if (v->es_bool) {
        if (N_(v) > dim && dim >= 0) {
            for (int k = dim; k < N_(v); k++) if (v->re[k] != 0) m_error(m, "%s: la máscara lógica es mayor que la matriz (%d > %d)", quien, N_(v), dim);
        }
        int cnt = 0;
        for (int k = 0; k < N_(v); k++) if (v->re[k] != 0) cnt++;
        s.p = m_alloc(m, sizeof(int) * (cnt + 1));
        cnt = 0;
        for (int k = 0; k < N_(v); k++) if (v->re[k] != 0) s.p[cnt++] = k;
        s.n = cnt; s.mascara = 1; s.f = v->f == 1 ? 1 : cnt; s.c = v->f == 1 ? cnt : 1;
        return s;
    }
    s.n = N_(v); s.f = v->f; s.c = v->c;
    s.p = m_alloc(m, sizeof(int) * (s.n + 1));
    for (int k = 0; k < s.n; k++) {
        double x = v->re[k];
        if (v->im && v->im[k] != 0) m_error(m, "%s: un índice no puede ser complejo", quien);
        if (x != floor(x)) m_error(m, "%s: el índice %g no es un entero", quien, x);
        if (x < 1) m_error(m, "%s: el índice debe ser positivo (recibió %g; los índices empiezan en 1)", quien, x);
        if (x > 2e9) m_error(m, "%s: índice demasiado grande", quien);
        s.p[k] = (int)x - 1;
    }
    return s;
}

static valor_t *indexar(motor_t *m, valor_t *v, nodo_t *ll)
{
    if (v->tipo == V_STR) m_error(m, "no se puede indexar un texto (usa part(texto, i))");
    if (v->tipo != V_MAT) m_error(m, "no se puede indexar una función");
    int na = ll->n;
    if (na == 0) return v;
    if (na == 1) {
        sel_t s = selector(m, ll->l[0], N_(v), "índice");
        for (int k = 0; k < s.n; k++) if (s.p[k] >= N_(v)) m_error(m, "índice fuera de rango: %d (la matriz %s tiene %d elementos)", s.p[k] + 1, v_dim(m, v), N_(v));
        int f, c;
        if (s.todo) { f = N_(v); c = 1; }
        else if (s.mascara) { f = (v->f == 1 && v->c != 1) ? 1 : s.n; c = (v->f == 1 && v->c != 1) ? s.n : 1; if (v->f != 1 && v->c != 1) { f = s.n; c = 1; } }
        else if ((s.f == 1 || s.c == 1) && v->f == 1 && v->c != 1) { f = 1; c = s.n; }
        else if ((s.f == 1 || s.c == 1) && v->c == 1 && v->f != 1) { f = s.n; c = 1; }
        else { f = s.f; c = s.c; }
        valor_t *r = v_mat(m, f, c, v->im != NULL);
        for (int k = 0; k < s.n; k++) { r->re[k] = v->re[s.p[k]]; if (v->im) r->im[k] = v->im[s.p[k]]; }
        r->es_bool = v->es_bool;
        v_simplificar(r);
        return r;
    }
    if (na != 2) m_error(m, "solo se admiten matrices de dos dimensiones");
    sel_t sf = selector(m, ll->l[0], v->f, "fila"), sc = selector(m, ll->l[1], v->c, "columna");
    for (int k = 0; k < sf.n; k++) if (sf.p[k] >= v->f) m_error(m, "fila fuera de rango: %d (la matriz es %s)", sf.p[k] + 1, v_dim(m, v));
    for (int k = 0; k < sc.n; k++) if (sc.p[k] >= v->c) m_error(m, "columna fuera de rango: %d (la matriz es %s)", sc.p[k] + 1, v_dim(m, v));
    valor_t *r = v_mat(m, sf.n, sc.n, v->im != NULL);
    for (int j = 0; j < sc.n; j++) for (int i = 0; i < sf.n; i++) {
        r->re[i + j * sf.n] = v->re[sf.p[i] + sc.p[j] * v->f];
        if (v->im) r->im[i + j * sf.n] = v->im[sf.p[i] + sc.p[j] * v->f];
    }
    r->es_bool = v->es_bool;
    v_simplificar(r);
    return r;
}

/* A(idx) = rhs  /  A(i,j) = rhs: devuelve la matriz nueva (en el arena) */
static valor_t *asignar_indice(motor_t *m, valor_t *v, nodo_t *ll, valor_t *rhs)
{
    if (rhs->tipo != V_MAT) m_error(m, "no se puede guardar un texto o una función dentro de una matriz");
    int na = ll->n, borrar = rhs->f == 0 && rhs->c == 0 && !rhs->es_bool;
    int cplx = v->im != NULL || rhs->im != NULL;
    if (na == 1) {
        sel_t s = selector(m, ll->l[0], N_(v), "asignación");
        int mx = 0;
        for (int k = 0; k < s.n; k++) if (s.p[k] + 1 > mx) mx = s.p[k] + 1;
        if (borrar) {
            if (v->f != 1 && v->c != 1 && N_(v) != 0) m_error(m, "borrar con un solo índice solo vale para vectores");
            char *del = m_alloc(m, N_(v) + 1);
            for (int k = 0; k < s.n; k++) { if (s.p[k] >= N_(v)) m_error(m, "borrar: índice fuera de rango (%d)", s.p[k] + 1); del[s.p[k]] = 1; }
            int keep = 0;
            for (int k = 0; k < N_(v); k++) if (!del[k]) keep++;
            valor_t *r = v->c == 1 && v->f != 1 ? v_mat(m, keep, 1, v->im != NULL) : v_mat(m, 1, keep, v->im != NULL);
            int q = 0;
            for (int k = 0; k < N_(v); k++) if (!del[k]) { r->re[q] = v->re[k]; if (v->im) r->im[q] = v->im[k]; q++; }
            return r;
        }
        if (N_(rhs) != 1 && N_(rhs) != s.n) m_error(m, "dimensiones incompatibles en la asignación: %d posiciones y %d valores", s.n, N_(rhs));
        int f = v->f, c = v->c;
        if (mx > N_(v)) {
            if (N_(v) == 0) { f = 1; c = mx; }
            else if (v->f == 1) c = mx;
            else if (v->c == 1) f = mx;
            else m_error(m, "índice fuera de rango: %d (la matriz %s no se puede ampliar con un solo índice)", mx, v_dim(m, v));
        }
        valor_t *r = v_mat(m, f, c, cplx);
        memcpy(r->re, v->re, sizeof(double) * N_(v));
        if (v->im) memcpy(r->im, v->im, sizeof(double) * N_(v));
        r->es_bool = v->es_bool && rhs->es_bool;
        if (N_(v) == 0) r->es_bool = rhs->es_bool;
        for (int k = 0; k < s.n; k++) {
            int q = N_(rhs) == 1 ? 0 : k;
            r->re[s.p[k]] = rhs->re[q];
            if (cplx) r->im[s.p[k]] = rhs->im ? rhs->im[q] : 0;
        }
        v_simplificar(r);
        return r;
    }
    if (na != 2) m_error(m, "solo se admiten matrices de dos dimensiones");
    sel_t sf = selector(m, ll->l[0], v->f, "fila"), sc = selector(m, ll->l[1], v->c, "columna");
    if (borrar) {
        if (sc.todo) {
            char *del = m_alloc(m, v->f + 1);
            for (int k = 0; k < sf.n; k++) { if (sf.p[k] >= v->f) m_error(m, "borrar: fila fuera de rango (%d)", sf.p[k] + 1); del[sf.p[k]] = 1; }
            int keep = 0;
            for (int i = 0; i < v->f; i++) if (!del[i]) keep++;
            valor_t *r = v_mat(m, keep, v->c, v->im != NULL);
            for (int j = 0; j < v->c; j++) { int q = 0; for (int i = 0; i < v->f; i++) if (!del[i]) { r->re[q + j * keep] = v->re[i + j * v->f]; if (v->im) r->im[q + j * keep] = v->im[i + j * v->f]; q++; } }
            return r;
        }
        if (sf.todo) {
            char *del = m_alloc(m, v->c + 1);
            for (int k = 0; k < sc.n; k++) { if (sc.p[k] >= v->c) m_error(m, "borrar: columna fuera de rango (%d)", sc.p[k] + 1); del[sc.p[k]] = 1; }
            int keep = 0;
            for (int j = 0; j < v->c; j++) if (!del[j]) keep++;
            valor_t *r = v_mat(m, v->f, keep, v->im != NULL);
            int q = 0;
            for (int j = 0; j < v->c; j++) if (!del[j]) { memcpy(r->re + q * v->f, v->re + j * v->f, sizeof(double) * v->f); if (v->im) memcpy(r->im + q * v->f, v->im + j * v->f, sizeof(double) * v->f); q++; }
            return r;
        }
        m_error(m, "para borrar hay que dejar una fila o una columna entera: A(2,:) = []");
    }
    int mf = v->f, mc = v->c;
    if (v->f == 0 && v->c == 0) { if (sf.todo) sf.n = rhs->f; if (sc.todo) sc.n = rhs->c; if (sf.todo) { sf.p = m_alloc(m, sizeof(int) * (sf.n + 1)); for (int i = 0; i < sf.n; i++) sf.p[i] = i; } if (sc.todo) { sc.p = m_alloc(m, sizeof(int) * (sc.n + 1)); for (int i = 0; i < sc.n; i++) sc.p[i] = i; } }
    for (int k = 0; k < sf.n; k++) if (sf.p[k] + 1 > mf) mf = sf.p[k] + 1;
    for (int k = 0; k < sc.n; k++) if (sc.p[k] + 1 > mc) mc = sc.p[k] + 1;
    int total = sf.n * sc.n;
    if (N_(rhs) != 1 && !(N_(rhs) == total && (rhs->f == sf.n || rhs->f == 1 || rhs->c == 1))) m_error(m, "dimensiones incompatibles en la asignación: región de %dx%d y valor de %s", sf.n, sc.n, v_dim(m, rhs));
    valor_t *r = v_mat(m, mf, mc, cplx);
    for (int j = 0; j < v->c; j++) for (int i = 0; i < v->f; i++) { r->re[i + j * mf] = v->re[i + j * v->f]; if (v->im) r->im[i + j * mf] = v->im[i + j * v->f]; }
    for (int j = 0; j < sc.n; j++) for (int i = 0; i < sf.n; i++) {
        int q = N_(rhs) == 1 ? 0 : i + j * sf.n;
        r->re[sf.p[i] + sc.p[j] * mf] = rhs->re[q];
        if (cplx) r->im[sf.p[i] + sc.p[j] * mf] = rhs->im ? rhs->im[q] : 0;
    }
    r->es_bool = v->es_bool && rhs->es_bool;
    v_simplificar(r);
    return r;
}

/* ======================================================================= formato de números */

void sal_agregar(char **s, size_t *tam, size_t *cap, const char *t)
{
    size_t l = strlen(t);
    if (*tam + l + 1 > *cap) {
        size_t nc = (*cap ? *cap * 2 : 256);
        while (nc < *tam + l + 1) nc *= 2;
        char *n = realloc(*s, nc);
        if (!n) return;
        *s = n; *cap = nc;
    }
    memcpy(*s + *tam, t, l + 1);
    *tam += l;
}

static void limpiar_exp(char *b)
{
    /* 1e+05 -> 1e5, 1e-05 -> 1e-5 (más corto y como Scilab) */
    char *e = strchr(b, 'e');
    if (!e) return;
    char *q = e + 1, *d = e + 1;
    int neg = 0;
    if (*q == '+') q++; else if (*q == '-') { neg = 1; q++; }
    while (*q == '0' && q[1]) q++;
    if (neg) *d++ = '-';
    while (*q) *d++ = *q++;
    *d = 0;
}

void formato_num(motor_t *m, double x, char *buf, int tam)
{
    if (x != x) { snprintf(buf, tam, "Nan"); return; }
    if (isinf(x)) { snprintf(buf, tam, x < 0 ? "-Inf" : "Inf"); return; }
    if (m->modo_frac && x != floor(x)) {
        long p, q;
        if (fabs(x) < 1e9 && num_fraccion(x, 10000, 1e-10, &p, &q) && q > 1) { snprintf(buf, tam, "%ld/%ld", p, q); return; }
    }
    if (x == floor(x) && fabs(x) < 1e15) { snprintf(buf, tam, "%.0f", x == 0 ? 0.0 : x); return; }
    snprintf(buf, tam, "%.*g", m->digitos, x);
    limpiar_exp(buf);
}

void formato_cplx(motor_t *m, double re, double im, char *buf, int tam)
{
    char a[40], b[40];
    formato_num(m, re, a, sizeof a);
    formato_num(m, fabs(im), b, sizeof b);
    if (im != im) snprintf(buf, tam, "%s + Nani", a);
    else snprintf(buf, tam, "%s %c %si", a, im < 0 ? '-' : '+', b);
}

static int decimales_de(const char *s)
{
    const char *p = strchr(s, '.');
    if (!p || strchr(s, 'e')) return 0;
    int n = 0;
    for (p++; isdigit((unsigned char)*p); p++) n++;
    return n;
}

void formatear_valor(motor_t *m, const valor_t *v, const char *nombre, char **sal, size_t *tam, size_t *cap)
{
    char b[256];
    if (v->tipo == V_STR) {
        snprintf(b, sizeof b, "%s = %s\n", nombre, v->txt);
        sal_agregar(sal, tam, cap, b);
        return;
    }
    if (v->tipo == V_FUN) {
        snprintf(b, sizeof b, "%s = función %s\n", nombre, v->txt);
        sal_agregar(sal, tam, cap, b);
        return;
    }
    if (N_(v) == 0) { snprintf(b, sizeof b, "%s = []\n", nombre); sal_agregar(sal, tam, cap, b); return; }
    if (N_(v) == 1) {
        if (v->es_bool) snprintf(b, sizeof b, "%s = %s\n", nombre, v->re[0] != 0 ? "T" : "F");
        else {
            char t[80];
            if (v->im) formato_cplx(m, v->re[0], v->im[0], t, sizeof t); else formato_num(m, v->re[0], t, sizeof t);
            snprintf(b, sizeof b, "%s = %s\n", nombre, t);
        }
        sal_agregar(sal, tam, cap, b);
        return;
    }
    int n = N_(v);
    char **cad = calloc(n, sizeof(char *));
    if (!cad) return;
    int maxdec = 0, usa_fijo = !v->im && !v->es_bool;
    if (usa_fijo) {
        double mx = 0, mn = 1e300;
        for (int k = 0; k < n; k++) {
            double a = fabs(v->re[k]);
            if (a != a || isinf(a)) continue;
            if (a > mx) mx = a;
            if (a != 0 && a < mn) mn = a;
        }
        if (mx >= 1e7 || (mn < 1e-4 && mn != 1e300) || m->modo_frac) usa_fijo = 0;
        else {
            for (int k = 0; k < n; k++) {
                if (v->re[k] != v->re[k] || isinf(v->re[k])) continue;
                char t[64];
                snprintf(t, sizeof t, "%.*g", m->digitos, v->re[k]);
                if (strchr(t, 'e')) { usa_fijo = 0; break; }
                int d = decimales_de(t);
                if (d > maxdec) maxdec = d;
            }
        }
    }
    int ancho = 1;
    for (int k = 0; k < n; k++) {
        char t[96];
        if (v->es_bool) snprintf(t, sizeof t, "%s", v->re[k] != 0 ? "T" : "F");
        else if (v->im) formato_cplx(m, v->re[k], v->im[k], t, sizeof t);
        else if (usa_fijo && v->re[k] == v->re[k] && !isinf(v->re[k]) && maxdec > 0) snprintf(t, sizeof t, "%.*f", maxdec, v->re[k]);
        else formato_num(m, v->re[k], t, sizeof t);
        cad[k] = strdup(t);
        if (cad[k] && (int)strlen(cad[k]) > ancho) ancho = (int)strlen(cad[k]);
    }
    snprintf(b, sizeof b, "%s =\n\n", nombre);
    sal_agregar(sal, tam, cap, b);
    int por_bloque = 78 / (ancho + 3);
    if (por_bloque < 1) por_bloque = 1;
    for (int j0 = 0; j0 < v->c; j0 += por_bloque) {
        int j1 = j0 + por_bloque < v->c ? j0 + por_bloque : v->c;
        if (por_bloque < v->c) {
            snprintf(b, sizeof b, "  columnas %d a %d\n\n", j0 + 1, j1);
            sal_agregar(sal, tam, cap, b);
        }
        for (int i = 0; i < v->f; i++) {
            for (int j = j0; j < j1; j++) {
                snprintf(b, sizeof b, "   %*s", ancho, cad[i + j * v->f] ? cad[i + j * v->f] : "");
                sal_agregar(sal, tam, cap, b);
            }
            sal_agregar(sal, tam, cap, "\n");
        }
        sal_agregar(sal, tam, cap, "\n");
    }
    for (int k = 0; k < n; k++) free(cad[k]);
    free(cad);
}

static void mostrar(motor_t *m, const char *nombre, const valor_t *v)
{
    char *s = NULL;
    size_t tam = 0, cap = 0;
    formatear_valor(m, v, nombre, &s, &tam, &cap);
    if (s) { if (m->emitir) m->emitir(m->emitir_ctx, s); free(s); }
}

/* ======================================================================= evaluación */

static int truthy(const valor_t *v)
{
    if (v->tipo != V_MAT) return 0;
    if (N_(v) == 0) return 0;
    for (int k = 0; k < N_(v); k++) if (v->re[k] == 0 && (!v->im || v->im[k] == 0)) return 0;
    return 1;
}

static int constante(motor_t *m, const char *s, valor_t **r)
{
    if (s[0] != '%') return 0;
    if (!strcmp(s, "%pi")) *r = v_real(m, 3.14159265358979323846);
    else if (!strcmp(s, "%e")) *r = v_real(m, 2.71828182845904523536);
    else if (!strcmp(s, "%i")) *r = v_cplx(m, 0, 1);
    else if (!strcmp(s, "%inf")) *r = v_real(m, INFINITY);
    else if (!strcmp(s, "%nan")) *r = v_real(m, NAN);
    else if (!strcmp(s, "%eps")) *r = v_real(m, 2.220446049250313e-16);
    else if (!strcmp(s, "%t") || !strcmp(s, "%T")) *r = v_bool(m, 1);
    else if (!strcmp(s, "%f") || !strcmp(s, "%F")) *r = v_bool(m, 0);
    else return 0;
    return 1;
}

static int llamar_usuario(motor_t *m, ufun_t *u, int na, valor_t **a, int nout, valor_t **out);
static int exec_nodo(motor_t *m, nodo_t *n);
static int ejecutar_texto_interno(motor_t *m, const char *texto);

static int llamar_nombre(motor_t *m, const char *nombre, int na, valor_t **a, int nout, valor_t **out)
{
    ufun_t *u = ufun_buscar(m, nombre);
    if (u) return llamar_usuario(m, u, na, a, nout, out);
    const builtin_t *b = builtin_buscar(nombre);
    if (!b) return -1;
    if (na < b->min || (b->max >= 0 && na > b->max)) {
        if (b->max < 0) m_error(m, "%s: se necesitan al menos %d argumentos (recibió %d); mira «help %s»", nombre, b->min, na, nombre);
        if (b->min == b->max) m_error(m, "%s: se necesitan %d argumentos (recibió %d); mira «help %s»", nombre, b->min, na, nombre);
        m_error(m, "%s: se esperan entre %d y %d argumentos (recibió %d); mira «help %s»", nombre, b->min, b->max, na, nombre);
    }
    for (int i = 0; i < 8; i++) out[i] = NULL;
    return b->fn(m, na, a, nout, out);
}

valor_t *llamar_funcion(motor_t *m, const char *nombre, int na, valor_t **a)
{
    valor_t *out[8];
    int n = llamar_nombre(m, nombre, na, a, 1, out);
    if (n < 0) m_error(m, "función no definida: %s", nombre);
    if (n < 1) m_error(m, "%s no devuelve ningún valor", nombre);
    return out[0];
}

static int llamar_usuario(motor_t *m, ufun_t *u, int na, valor_t **a, int nout, valor_t **out)
{
    nodo_t *f = u->def;
    if (m->nivel >= 40) m_error(m, "recursión demasiado profunda en %s (más de 40 llamadas anidadas)", u->nombre);
    if (na > f->np) m_error(m, "%s: admite %d argumentos y recibió %d", u->nombre, f->np, na);
    amb_empujar(m);
    m->nivel++;
    amb_actual(m)->nargin = na; amb_actual(m)->nargout = nout;
    for (int i = 0; i < na; i++) var_poner(m, f->nombres[i], a[i]);
    int flujo = exec_nodo(m, f->a);
    (void)flujo;
    int cuantos = nout < 1 ? (f->ns > 0 ? 1 : 0) : nout;
    if (cuantos > f->ns) {
        if (nout >= 1) { m->nivel--; amb_sacar(m); m_error(m, "%s devuelve %d valores y se pidieron %d", u->nombre, f->ns, nout); }
        cuantos = f->ns;
    }
    int hecho = 0;
    for (int i = 0; i < cuantos; i++) {
        valor_t *v = amb_buscar(amb_actual(m), f->nombres[f->np + i]) ? amb_buscar(amb_actual(m), f->nombres[f->np + i])->v : NULL;
        if (!v) {
            if (i == 0 && nout < 1) break;
            char nm[40];
            snprintf(nm, sizeof nm, "%s", f->nombres[f->np + i]);
            m->nivel--; amb_sacar(m);
            m_error(m, "la variable de salida «%s» de %s no tiene valor (asígnala dentro de la función)", nm, u->nombre);
        }
        out[i] = v; hecho++;
    }
    /* copiar las salidas al arena antes de destruir el ámbito */
    valor_t *copias[8];
    for (int i = 0; i < hecho && i < 8; i++) copias[i] = NULL;
    marca_t k0 = { NULL, 0 };
    (void)k0;
    for (int i = 0; i < hecho && i < 8; i++) copias[i] = v_copia(m, out[i]);
    m->nivel--;
    amb_sacar(m);
    for (int i = 0; i < hecho && i < 8; i++) out[i] = copias[i];
    return hecho;
}

static valor_t *eval_id(motor_t *m, nodo_t *n)
{
    valor_t *v = var_buscar(m, n->s);
    if (v) return v;
    if (constante(m, n->s, &v)) return v;
    const builtin_t *b = builtin_buscar(n->s);
    ufun_t *u = ufun_buscar(m, n->s);
    if (u && u->def->np == 0) { valor_t *o[8]; int c = llamar_usuario(m, u, 0, NULL, 1, o); if (c < 1) m_error(m, "%s no devuelve ningún valor", n->s); return o[0]; }
    if (b && b->min == 0 && (b->max == 0 || !strcmp(b->nombre, "rand") || !strcmp(b->nombre, "clock") || !strcmp(b->nombre, "toc") || !strcmp(b->nombre, "tic") || !strcmp(b->nombre, "getdate"))) {
        valor_t *o[8];
        int c = b->fn(m, 0, NULL, 1, o);
        if (c < 1) m_error(m, "%s no devuelve ningún valor", n->s);
        return o[0];
    }
    if (u || b) { valor_t *f = v_str(m, n->s); f->tipo = V_FUN; return f; }
    m_error(m, "variable o función no definida: %s", n->s);
}

#define MAX_ARGS 24

static int eval_llam(motor_t *m, nodo_t *n, int nout, valor_t **out)
{
    nodo_t *cal = n->a;
    if (cal->tipo == N_ID) {
        valor_t *var = var_buscar(m, cal->s);
        if (var && var->tipo != V_FUN) { out[0] = indexar(m, var, n); return 1; }
        valor_t *args[MAX_ARGS];
        if (n->n > MAX_ARGS) m_error(m, "demasiados argumentos");
        for (int i = 0; i < n->n; i++) {
            if (n->l[i]->tipo == N_DOSPUNTOS) { args[i] = v_str(m, ":"); continue; }
            args[i] = eval(m, n->l[i]);
        }
        const char *nombre = var ? var->txt : cal->s;
        int c = llamar_nombre(m, nombre, n->n, args, nout, out);
        if (c < 0) m_error(m, "variable o función no definida: %s", nombre);
        return c;
    }
    valor_t *b = eval(m, cal);
    out[0] = indexar(m, b, n);
    return 1;
}

static valor_t *eval(motor_t *m, nodo_t *n)
{
    switch (n->tipo) {
    case N_NUM: return v_real(m, n->num);
    case N_STR: return v_str(m, n->s);
    case N_ID: return eval_id(m, n);
    case N_DOLAR:
        if (!m->en_indice) m_error(m, "«$» solo se puede usar dentro de un índice");
        return v_real(m, m->dolar);
    case N_DOSPUNTOS: m_error(m, "«:» solo se puede usar como índice");
    case N_UNA: {
        valor_t *a = eval(m, n->a);
        return op_unaria(m, n->op, a);
    }
    case N_TRANSP: {
        valor_t *a = eval(m, n->a);
        return v_transp(m, a, n->op == '\'');
    }
    case N_BIN: {
        valor_t *a = eval(m, n->a);
        valor_t *b = eval(m, n->b);
        return op_binaria(m, n->op, a, b);
    }
    case N_RANGO: {
        valor_t *a = eval(m, n->a), *c = eval(m, n->c);
        double ini = v_escalar(m, a, "rango"), fin = v_escalar(m, c, "rango"), paso = 1;
        if (n->b) paso = v_escalar(m, eval(m, n->b), "rango");
        return hacer_rango(m, ini, paso, fin);
    }
    case N_MATRIZ: {
        if (n->n == 0) return v_vacio(m);
        valor_t **filas = m_alloc(m, sizeof(valor_t *) * n->n);
        int solo_texto = 1;
        for (int i = 0; i < n->n; i++) {
            nodo_t *fn = n->l[i];
            valor_t **els = m_alloc(m, sizeof(valor_t *) * (fn->n + 1));
            int todos_texto = 1;
            for (int j = 0; j < fn->n; j++) { els[j] = eval(m, fn->l[j]); if (els[j]->tipo != V_STR) todos_texto = 0; }
            if (todos_texto && fn->n > 0) {
                size_t tot = 1;
                for (int j = 0; j < fn->n; j++) tot += strlen(els[j]->txt);
                valor_t *s = v_nuevo(m, V_STR, 1, 1, 0, tot);
                s->txt[0] = 0;
                for (int j = 0; j < fn->n; j++) strcat(s->txt, els[j]->txt);
                filas[i] = s;
            } else {
                solo_texto = 0;
                for (int j = 0; j < fn->n; j++) if (els[j]->tipo != V_MAT) m_error(m, "no se pueden mezclar textos y números en una matriz");
                filas[i] = concat_h(m, els, fn->n);
            }
        }
        if (solo_texto) {
            if (n->n == 1) return filas[0];
            m_error(m, "no se admiten matrices de textos con varias filas");
        }
        return n->n == 1 ? filas[0] : concat_v(m, filas, n->n);
    }
    case N_LLAM: {
        valor_t *out[8];
        int c = eval_llam(m, n, 1, out);
        if (c < 1) m_error(m, "la función no devuelve ningún valor");
        return out[0];
    }
    default: m_error(m, "expresión no válida");
    }
}

/* ======================================================================= sentencias */

static void comprobar_pasos(motor_t *m)
{
    if (m->interrumpido) m_error(m, "ejecución interrumpida");
    if (m->limite && ++m->pasos > m->limite) m_error(m, "se superó el límite de %ld pasos de ejecución (¿un bucle infinito?)", m->limite);
}

static int exec_bloque(motor_t *m, nodo_t *b)
{
    for (int i = 0; i < b->n; i++) {
        marca_t k = m_marca(m);
        int fl = exec_nodo(m, b->l[i]);
        m_soltar(m, k);
        if (fl) return fl;
    }
    return 0;
}

static void asignar_var_o_indice(motor_t *m, nodo_t *lv, valor_t *rhs)
{
    if (lv->tipo == N_ID) {
        if (!strcmp(lv->s, "~")) return;
        if (lv->s[0] == '%') m_error(m, "«%s» es una constante y no se puede cambiar", lv->s);
        var_poner(m, lv->s, rhs);
        return;
    }
    valor_t *cur = var_buscar(m, lv->a->s);
    if (cur && cur->tipo != V_MAT) m_error(m, "«%s» no es una matriz: no se puede asignar por índice", lv->a->s);
    valor_t *base = cur ? cur : v_vacio(m);
    valor_t *nv = asignar_indice(m, base, lv, rhs);
    var_poner(m, lv->a->s, nv);
}

static int exec_nodo(motor_t *m, nodo_t *n)
{
    comprobar_pasos(m);
    switch (n->tipo) {
    case S_BLOQUE: return exec_bloque(m, n);
    case S_FUNC: definir_funcion(m, n); return 0;
    case S_BREAK: return 1;
    case S_CONT: return 2;
    case S_RETURN: return 3;
    case S_EXPR: {
        nodo_t *e = n->a;
        valor_t *out[8], *r = NULL;
        int c = 1;
        if (e->tipo == N_ID && var_buscar(m, e->s)) { if (n->mostrar) mostrar(m, e->s, var_buscar(m, e->s)); return 0; }
        if (e->tipo == N_LLAM) c = eval_llam(m, e, 0, out), r = c > 0 ? out[0] : NULL;
        else if (e->tipo == N_ID && !constante(m, e->s, &r) && (builtin_buscar(e->s) || ufun_buscar(m, e->s))) {
            const builtin_t *b = builtin_buscar(e->s);
            ufun_t *u = ufun_buscar(m, e->s);
            if (u) c = llamar_usuario(m, u, 0, NULL, 0, out);
            else if (b->min == 0) c = b->fn(m, 0, NULL, 0, out);
            else m_error(m, "%s: faltan argumentos; mira «help %s»", e->s, e->s);
            r = c > 0 ? out[0] : NULL;
        } else r = eval(m, e);
        if (r) {
            if (r->tipo == V_MAT || r->tipo == V_STR) var_poner(m, "ans", r);
            if (n->mostrar) mostrar(m, "ans", r);
        }
        return 0;
    }
    case S_ASIG: {
        if (n->n > 1 || (n->l[0]->tipo == N_ID && n->a->tipo == N_LLAM && n->n > 1)) {
            valor_t *out[8];
            if (n->n > 8) m_error(m, "demasiadas variables a la izquierda del «=»");
            int c;
            if (n->a->tipo == N_LLAM) c = eval_llam(m, n->a, n->n, out);
            else if (n->a->tipo == N_ID) { valor_t *a0[1]; c = llamar_nombre(m, n->a->s, 0, a0, n->n, out); if (c < 0) m_error(m, "función no definida: %s", n->a->s); }
            else { out[0] = eval(m, n->a); c = 1; }
            if (c < n->n) m_error(m, "la expresión devuelve %d valores y hay %d variables a la izquierda", c, n->n);
            for (int i = 0; i < n->n; i++) {
                asignar_var_o_indice(m, n->l[i], out[i]);
                if (n->mostrar && strcmp(n->l[i]->s ? n->l[i]->s : "", "~")) {
                    nodo_t *lv = n->l[i];
                    const char *nm = lv->tipo == N_ID ? lv->s : lv->a->s;
                    mostrar(m, nm, var_buscar(m, nm));
                }
            }
            return 0;
        }
        valor_t *rhs;
        if (n->a->tipo == N_LLAM) {
            valor_t *out[8];
            int c = eval_llam(m, n->a, 1, out);
            if (c < 1) m_error(m, "la expresión no devuelve ningún valor para asignar");
            rhs = out[0];
        } else rhs = eval(m, n->a);
        asignar_var_o_indice(m, n->l[0], rhs);
        if (n->mostrar) {
            nodo_t *lv = n->l[0];
            const char *nm = lv->tipo == N_ID ? lv->s : lv->a->s;
            mostrar(m, nm, var_buscar(m, nm));
        }
        return 0;
    }
    case S_IF: {
        for (int i = 0; i + 1 < n->n; i += 2) {
            valor_t *c = eval(m, n->l[i]);
            if (truthy(c)) return exec_nodo(m, n->l[i + 1]);
        }
        if (n->c) return exec_nodo(m, n->c);
        return 0;
    }
    case S_WHILE: {
        for (;;) {
            comprobar_pasos(m);
            marca_t k = m_marca(m);
            int ok = truthy(eval(m, n->a));
            m_soltar(m, k);
            if (!ok) break;
            int fl = exec_nodo(m, n->b);
            if (fl == 1) break;
            if (fl == 3) return 3;
        }
        return 0;
    }
    case S_FOR: {
        if (n->a->tipo == N_RANGO) {
            double ini = v_escalar(m, eval(m, n->a->a), "for"), fin = v_escalar(m, eval(m, n->a->c), "for"), paso = n->a->b ? v_escalar(m, eval(m, n->a->b), "for") : 1;
            if (paso == 0) return 0;
            double cnt = floor((fin - ini) / paso * (1 + 1e-14) + 1e-10) + 1;
            for (double i = 0; i < cnt; i++) {
                comprobar_pasos(m);
                var_poner(m, n->s, v_real(m, ini + i * paso));
                int fl = exec_nodo(m, n->b);
                if (fl == 1) break;
                if (fl == 3) return 3;
            }
            return 0;
        }
        valor_t *v = eval(m, n->a);
        if (v->tipo != V_MAT) m_error(m, "for: se esperaba un rango o una matriz");
        marca_t k = m_marca(m);
        valor_t *copia = v_copia(m, v);
        for (int j = 0; j < copia->c; j++) {
            comprobar_pasos(m);
            marca_t k2 = m_marca(m);
            valor_t *col = v_mat(m, copia->f, 1, copia->im != NULL);
            memcpy(col->re, copia->re + j * copia->f, sizeof(double) * copia->f);
            if (copia->im) memcpy(col->im, copia->im + j * copia->f, sizeof(double) * copia->f);
            var_poner(m, n->s, col);
            m_soltar(m, k2);
            int fl = exec_nodo(m, n->b);
            if (fl == 1) break;
            if (fl == 3) { m_soltar(m, k); return 3; }
        }
        (void)k;
        return 0;
    }
    case S_SELECT: {
        valor_t *x = eval(m, n->a);
        for (int i = 0; i + 1 < n->n; i += 2) {
            valor_t *c = eval(m, n->l[i]);
            int igual = 0;
            if (x->tipo == V_STR && c->tipo == V_STR) igual = !strcmp(x->txt, c->txt);
            else if (x->tipo == V_MAT && c->tipo == V_MAT && N_(x) == 1 && N_(c) == 1) igual = x->re[0] == c->re[0];
            if (igual) return exec_nodo(m, n->l[i + 1]);
        }
        if (n->c) return exec_nodo(m, n->c);
        return 0;
    }
    default: m_error(m, "sentencia no válida");
    }
}

static int ejecutar_texto_interno(motor_t *m, const char *texto)
{
    analiz_t p;
    nodo_t *b = analizar_texto(&p, m, texto);
    return exec_nodo(m, b);
}

/* ======================================================================= funciones como argumento */

struct llam {
    int     tipo;               /* 0 de la persona, 1 integrada, 2 expresión */
    char    nombre[48];
    ufun_t *u;
    const builtin_t *b;
    nodo_t *expr;
    char    var1[8], var2[8];
    int     nparam;
};

static int es_identificador(const char *s)
{
    if (!isalpha((unsigned char)*s) && *s != '_' && *s != '%') return 0;
    for (; *s; s++) if (!isalnum((unsigned char)*s) && *s != '_') return 0;
    return 1;
}

llam_t *llam_preparar(motor_t *m, const valor_t *f, int nparam)
{
    llam_t *c = m_alloc(m, sizeof *c);
    c->nparam = nparam;
    if (f->tipo == V_MAT) m_error(m, "se esperaba una función (nombre o expresión entre comillas), no un número");
    snprintf(c->nombre, sizeof c->nombre, "%s", f->txt);
    if (es_identificador(f->txt) && funcion_existe(m, f->txt)) {
        c->u = ufun_buscar(m, f->txt);
        if (c->u) { c->tipo = 0; return c; }
        c->b = builtin_buscar(f->txt); c->tipo = 1;
        return c;
    }
    if (f->tipo == V_FUN) m_error(m, "función no definida: %s", f->txt);
    /* expresión en x (o en t, y para las EDO) */
    analiz_t p;
    nodo_t *b = analizar_texto(&p, m, f->txt);
    if (b->n != 1 || b->l[0]->tipo != S_EXPR) m_error(m, "la expresión «%s» no es válida como función", f->txt);
    c->tipo = 2; c->expr = b->l[0]->a;
    snprintf(c->var1, sizeof c->var1, nparam >= 2 ? "t" : "x");
    snprintf(c->var2, sizeof c->var2, "y");
    return c;
}

const char *llam_texto(llam_t *c) { return c->nombre; }

static valor_t *llam_invocar(motor_t *m, llam_t *c, int na, valor_t **a)
{
    comprobar_pasos(m);
    if (c->tipo == 2) {
        amb_empujar(m);
        m->nivel++;
        var_poner(m, c->var1, a[0]);
        if (na > 1) var_poner(m, c->var2, a[1]);
        valor_t *r = NULL;
        /* la evaluación puede fallar: el ámbito se limpia en el manejador de errores de motor_ejecutar */
        r = v_copia(m, eval(m, c->expr));
        m->nivel--;
        amb_sacar(m);
        return r;
    }
    valor_t *out[8];
    int n = c->tipo == 0 ? llamar_usuario(m, c->u, na, a, 1, out) : (na < c->b->min || (c->b->max >= 0 && na > c->b->max) ? -2 : c->b->fn(m, na, a, 1, out));
    if (n == -2) m_error(m, "%s: número de argumentos no válido", c->nombre);
    if (n < 1) m_error(m, "la función %s no devuelve ningún valor", c->nombre);
    return out[0];
}

double llam_real(motor_t *m, llam_t *c, double x)
{
    marca_t k = m_marca(m);
    valor_t *a[1] = { v_real(m, x) };
    valor_t *r = llam_invocar(m, c, 1, a);
    if (r->tipo != V_MAT || N_(r) != 1) m_error(m, "la función %s debe devolver un solo número (devolvió %s)", c->nombre, r->tipo == V_MAT ? v_dim(m, r) : "texto");
    double v = r->re[0];
    if (r->im && r->im[0] != 0) {
        if (m->tolerante) v = NAN;
        else m_error(m, "la función %s devolvió un número complejo", c->nombre);
    }
    m_soltar(m, k);
    return v;
}

int llam_vec(motor_t *m, llam_t *c, double t, const double *y, int n, double *dy)
{
    marca_t k = m_marca(m);
    valor_t *yv = v_mat(m, n, 1, 0);
    memcpy(yv->re, y, sizeof(double) * n);
    valor_t *a[2] = { v_real(m, t), yv };
    int dos = c->tipo == 2 || (c->tipo == 0 && c->u->def->np >= 2) || c->tipo == 1;
    if (!dos) { a[0] = yv; }
    valor_t *r = llam_invocar(m, c, dos ? 2 : 1, a);
    if (r->tipo != V_MAT || N_(r) != n) m_error(m, "la función %s debe devolver %d valores (devolvió %s)", c->nombre, n, r->tipo == V_MAT ? v_dim(m, r) : "texto");
    for (int i = 0; i < n; i++) dy[i] = r->re[i];
    m_soltar(m, k);
    return 0;
}

int llam_vec_x(motor_t *m, llam_t *c, const double *x, int n, double *fx)
{
    marca_t k = m_marca(m);
    valor_t *xv = v_mat(m, n, 1, 0);
    memcpy(xv->re, x, sizeof(double) * n);
    valor_t *a[1] = { xv };
    valor_t *r = llam_invocar(m, c, 1, a);
    if (r->tipo != V_MAT || N_(r) != n) m_error(m, "la función %s debe devolver %d valores, uno por incógnita (devolvió %s)", c->nombre, n, r->tipo == V_MAT ? v_dim(m, r) : "texto");
    for (int i = 0; i < n; i++) fx[i] = r->re[i];
    m_soltar(m, k);
    return 0;
}

/* ======================================================================= API pública */

motor_t *motor_nuevo(void)
{
    motor_t *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->digitos = 10;
    m->estado_rand = 0x9E3779B97F4A7C15ULL;
    m->ambitos = calloc(8, sizeof(ambito_t));
    m->cap_ambitos = 8; m->nambitos = 1;
    m->fig.rejilla = 1; m->fig.leyenda = 1;
    return m;
}

static void liberar_todo(motor_t *m)
{
    m->tolerante = 0;
    while (m->nambitos > 1) amb_sacar(m);
    m->nivel = 0; m->en_indice = 0;
    m_soltar(m, (marca_t){ NULL, 0 });
    pool_liberar(&m->pool_a);
}

void motor_liberar(motor_t *m)
{
    if (!m) return;
    liberar_todo(m);
    num_memoria(NULL, NULL);
    amb_vaciar(&m->ambitos[0]);
    free(m->ambitos);
    for (int i = 0; i < m->nufuns; i++) pool_liberar(&m->ufuns[i].pool);
    free(m->ufuns);
    for (int i = 0; i < m->fig.n; i++) { free(m->fig.trazas[i].x); free(m->fig.trazas[i].y); }
    free(m);
}

void motor_salida(motor_t *m, motor_emitir_t f, void *ctx) { m->emitir = f; m->emitir_ctx = ctx; }
void motor_gancho_exportar(motor_t *m, motor_exportar_t f, void *ctx) { m->exportar = f; m->exportar_ctx = ctx; }
const char *motor_error(const motor_t *m) { return m->err; }
void motor_limite_pasos(motor_t *m, long pasos) { m->limite = pasos; }
void motor_interrumpir(motor_t *m) { m->interrumpido = 1; }
figura_t *motor_figura(motor_t *m) { return &m->fig; }
void fig_cambio(motor_t *m) { m->fig.version++; }

int motor_ejecutar(motor_t *m, const char *texto)
{
    m->err[0] = 0; m->salir = 0; m->pasos = 0; m->interrumpido = 0;
    num_memoria(num_arena, m);
    if (setjmp(m->salto)) { liberar_todo(m); return -1; }
    ejecutar_texto_interno(m, texto);
    liberar_todo(m);
    return m->salir ? 1 : 0;
}

int motor_ejecutar_archivo(motor_t *m, const char *ruta)
{
    FILE *f = fopen(ruta, "rb");
    if (!f) { snprintf(m->err, sizeof m->err, "no se puede abrir «%s»", ruta); return -1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > 8 * 1024 * 1024) { fclose(f); snprintf(m->err, sizeof m->err, "«%s» es demasiado grande", ruta); return -1; }
    char *t = malloc((size_t)n + 1);
    if (!t) { fclose(f); snprintf(m->err, sizeof m->err, "memoria insuficiente"); return -1; }
    size_t k = fread(t, 1, (size_t)n, f);
    t[k] = 0;
    fclose(f);
    int r = motor_ejecutar(m, t);
    free(t);
    return r;
}

int motor_evaluar_real(motor_t *m, const char *expr, double *res)
{
    m->err[0] = 0; m->pasos = 0; m->interrumpido = 0;
    num_memoria(num_arena, m);
    if (setjmp(m->salto)) { liberar_todo(m); return -1; }
    analiz_t p;
    nodo_t *b = analizar_texto(&p, m, expr);
    if (b->n != 1 || b->l[0]->tipo != S_EXPR) m_error(m, "se esperaba una expresión");
    valor_t *v = eval(m, b->l[0]->a);
    *res = v_escalar(m, v, "expresión");
    liberar_todo(m);
    return 0;
}

int motor_muestrear(motor_t *m, const char *funcion, const double *x, int n, double *y)
{
    m->err[0] = 0; m->pasos = 0; m->interrumpido = 0;
    num_memoria(num_arena, m);
    if (setjmp(m->salto)) { m->tolerante = 0; liberar_todo(m); return -1; }
    valor_t *f = v_str(m, funcion);
    llam_t *c = llam_preparar(m, f, 1);
    m->tolerante = 1;
    for (int i = 0; i < n; i++) y[i] = llam_real(m, c, x[i]);     /* un valor complejo (log de un negativo...) deja un hueco */
    m->tolerante = 0;
    liberar_todo(m);
    return 0;
}

int motor_n_variables(const motor_t *m) { return m->ambitos[0].n; }
const char *motor_nombre_variable(const motor_t *m, int i) { return i >= 0 && i < m->ambitos[0].n ? m->ambitos[0].vars[i].nombre : ""; }

void motor_resumen_variable(motor_t *m, int i, char *buf, int tam)
{
    if (i < 0 || i >= m->ambitos[0].n) { buf[0] = 0; return; }
    valor_t *v = m->ambitos[0].vars[i].v;
    char t[80];
    if (v->tipo == V_STR) snprintf(buf, tam, "%s = \"%.30s\"", m->ambitos[0].vars[i].nombre, v->txt);
    else if (v->tipo == V_FUN) snprintf(buf, tam, "%s: función", m->ambitos[0].vars[i].nombre);
    else if (N_(v) == 1) {
        if (v->im) formato_cplx(m, v->re[0], v->im[0], t, sizeof t); else formato_num(m, v->re[0], t, sizeof t);
        snprintf(buf, tam, "%s = %s", m->ambitos[0].vars[i].nombre, t);
    } else snprintf(buf, tam, "%s: matriz %dx%d", m->ambitos[0].vars[i].nombre, v->f, v->c);
}

int motor_valor_matriz(motor_t *m, const char *nombre, int *f, int *c, const double **re, const double **im)
{
    valor_t *v = var_buscar(m, nombre);
    if (!v || v->tipo != V_MAT) return -1;
    *f = v->f; *c = v->c; *re = v->re; *im = v->im;
    return 0;
}

int motor_n_funciones(void) { return motor_n_builtins; }
const char *motor_nombre_funcion(int i) { return i >= 0 && i < motor_n_builtins ? motor_builtins[i].nombre : ""; }

const char *motor_ayuda(const char *nombre)
{
    for (int i = 0; i < motor_n_builtins; i++) if (!strcmp(motor_builtins[i].nombre, nombre)) return motor_builtins[i].ayuda;
    return NULL;
}

int motor_completar(const motor_t *m, const char *prefijo, const char **lista, int max)
{
    int n = 0, lp = (int)strlen(prefijo);
    if (lp == 0) return 0;
    for (int i = 0; i < motor_n_builtins && n < max; i++) if (!strncmp(motor_builtins[i].nombre, prefijo, lp)) lista[n++] = motor_builtins[i].nombre;
    for (int i = 0; i < m->nufuns && n < max; i++) if (!strncmp(m->ufuns[i].nombre, prefijo, lp)) lista[n++] = m->ufuns[i].nombre;
    for (int i = 0; i < m->ambitos[0].n && n < max; i++) if (!strncmp(m->ambitos[0].vars[i].nombre, prefijo, lp)) lista[n++] = m->ambitos[0].vars[i].nombre;
    return n;
}

/* ======================================================================= funciones integradas (1): matemáticas elementales */

#define M_LN10_ 2.30258509299404568402
#define BI(n) static int bi_##n(motor_t *m, int na, valor_t **a, int nout, valor_t **out)
#define NOUSO (void)m; (void)na; (void)a; (void)nout; (void)out
#define RET(v) do { out[0] = (v); return 1; } while (0)

static valor_t *num_arg(motor_t *m, valor_t *v, const char *q)
{
    if (v->tipo != V_MAT) m_error(m, "%s: se esperaba un número o una matriz", q);
    return v;
}

static c_t c_sqrt_(c_t a)
{
    double r = hypot(a.r, a.i);
    if (r == 0) return c_mk(0, 0);
    double s = sqrt((r + fabs(a.r)) / 2);
    if (a.r >= 0) return c_mk(s, a.i / (2 * s));
    return c_mk(fabs(a.i) / (2 * s), a.i < 0 ? -s : s);
}
static c_t c_sin_(c_t a) { return c_mk(sin(a.r) * cosh(a.i), cos(a.r) * sinh(a.i)); }
static c_t c_cos_(c_t a) { return c_mk(cos(a.r) * cosh(a.i), -sin(a.r) * sinh(a.i)); }
static c_t c_tan_(c_t a) { return c_div(c_sin_(a), c_cos_(a)); }
static c_t c_sinh_(c_t a) { return c_mk(sinh(a.r) * cos(a.i), cosh(a.r) * sin(a.i)); }
static c_t c_cosh_(c_t a) { return c_mk(cosh(a.r) * cos(a.i), sinh(a.r) * sin(a.i)); }
static c_t c_tanh_(c_t a) { return c_div(c_sinh_(a), c_cosh_(a)); }
static c_t c_log10_(c_t a) { c_t l = c_log(a); return c_mk(l.r / M_LN10_, l.i / M_LN10_); }
static c_t c_log2_(c_t a) { c_t l = c_log(a); return c_mk(l.r / 0.69314718055994530942, l.i / 0.69314718055994530942); }
static c_t c_asin_(c_t z)
{
    c_t iz = c_mk(-z.i, z.r), uz = c_mul(z, z), s = c_sqrt_(c_mk(1 - uz.r, -uz.i));
    c_t l = c_log(c_mk(iz.r + s.r, iz.i + s.i));
    return c_mk(l.i, -l.r);
}
static c_t c_acos_(c_t z) { c_t s = c_asin_(z); return c_mk(1.57079632679489661923 - s.r, -s.i); }
static c_t c_acosh_(c_t z) { c_t a = c_sqrt_(c_mk(z.r - 1, z.i)), b = c_sqrt_(c_mk(z.r + 1, z.i)); c_t p = c_mul(a, b); return c_log(c_mk(z.r + p.r, z.i + p.i)); }
static c_t c_atanh_(c_t z)
{
    c_t n = c_mk(1 + z.r, z.i), d = c_mk(1 - z.r, -z.i);
    c_t l = c_log(c_div(n, d));
    return c_mk(l.r / 2, l.i / 2);
}
static c_t c_atan_(c_t z)
{
    /* atan z = (i/2) ln((i + z)/(i - z)) */
    c_t q = c_div(c_mk(z.r, 1 + z.i), c_mk(-z.r, 1 - z.i));
    c_t l = c_log(q);
    return c_mk(-l.i / 2, l.r / 2);
}
static int f_neg(double x) { return x < 0; }
static int f_uno(double x) { return x > 1 || x < -1; }
static int f_menor1(double x) { return x < 1; }
static int f_nunca(double x) { (void)x; return 0; }

static valor_t *mapa(motor_t *m, valor_t *x, double (*fr)(double), c_t (*fc)(c_t), int (*fuera)(double), const char *q)
{
    num_arg(m, x, q);
    int cplx = x->im != NULL;
    if (cplx && !fc) {
        v_exigir_real(m, x, q);       /* sin parte imaginaria útil: sigue siendo real */
        cplx = 0;
    }
    if (!cplx && fc && fuera) for (int k = 0; k < N_(x); k++) if (fuera(x->re[k])) { cplx = 1; break; }
    valor_t *r = v_mat(m, x->f, x->c, cplx);
    for (int k = 0; k < N_(x); k++) {
        if (cplx) { c_t z = fc(el(x, k)); r->re[k] = z.r; r->im[k] = z.i; }
        else r->re[k] = fr(x->re[k]);
    }
    v_simplificar(r);
    return r;
}

static double f_round_(double x) { return round(x); }
static double f_fix_(double x) { return trunc(x); }
static double f_sign_(double x) { return x > 0 ? 1 : x < 0 ? -1 : 0; }
static double f_sqrt_(double x) { return sqrt(x); }
static double f_exp_(double x) { return exp(x); }
static double f_log_(double x) { return log(x); }
static double f_log10_(double x) { return log10(x); }
static double f_log2_(double x) { return log2(x); }
static double f_sin_(double x) { return sin(x); }
static double f_cos_(double x) { return cos(x); }
static double f_tan_(double x) { return tan(x); }
static double f_asin_(double x) { return asin(x); }
static double f_acos_(double x) { return acos(x); }
static double f_atan_(double x) { return atan(x); }
static double f_sinh_(double x) { return sinh(x); }
static double f_cosh_(double x) { return cosh(x); }
static double f_tanh_(double x) { return tanh(x); }
static double f_asinh_(double x) { return asinh(x); }
static double f_acosh_(double x) { return acosh(x); }
static double f_atanh_(double x) { return atanh(x); }
static double f_floor_(double x) { return floor(x); }
static double f_ceil_(double x) { return ceil(x); }
static double f_gamma_(double x) { return tgamma(x); }
static double f_erf_(double x) { return erf(x); }
static double f_cbrt_(double x) { return cbrt(x); }
static double f_sec_(double x) { return 1 / cos(x); }
static double f_csc_(double x) { return 1 / sin(x); }
static double f_cot_(double x) { return 1 / tan(x); }
static double f_deg_(double x) { return x * 180.0 / M_PI; }
static double f_rad_(double x) { return x * M_PI / 180.0; }
static c_t c_exp_(c_t a) { return c_exp(a); }
static c_t c_log_(c_t a) { return c_log(a); }

#define MAP(nombre, fr, fc, fu) BI(nombre) { NOUSO; RET(mapa(m, a[0], fr, fc, fu, #nombre)); }
MAP(sqrt, f_sqrt_, c_sqrt_, f_neg)
MAP(exp, f_exp_, c_exp_, f_nunca)
MAP(log, f_log_, c_log_, f_neg)
MAP(log10, f_log10_, c_log10_, f_neg)
MAP(log2, f_log2_, c_log2_, f_neg)
MAP(sin, f_sin_, c_sin_, f_nunca)
MAP(cos, f_cos_, c_cos_, f_nunca)
MAP(tan, f_tan_, c_tan_, f_nunca)
MAP(asin, f_asin_, c_asin_, f_uno)
MAP(acos, f_acos_, c_acos_, f_uno)
MAP(atan1, f_atan_, c_atan_, f_nunca)
MAP(sinh, f_sinh_, c_sinh_, f_nunca)
MAP(cosh, f_cosh_, c_cosh_, f_nunca)
MAP(tanh, f_tanh_, c_tanh_, f_nunca)
MAP(asinh, f_asinh_, NULL, f_nunca)
MAP(acosh, f_acosh_, c_acosh_, f_menor1)
MAP(atanh, f_atanh_, c_atanh_, f_uno)
MAP(floor, f_floor_, NULL, f_nunca)
MAP(ceil, f_ceil_, NULL, f_nunca)
MAP(round, f_round_, NULL, f_nunca)
MAP(fix, f_fix_, NULL, f_nunca)
MAP(sign, f_sign_, NULL, f_nunca)
MAP(gamma, f_gamma_, NULL, f_nunca)
MAP(erf, f_erf_, NULL, f_nunca)
MAP(cbrt, f_cbrt_, NULL, f_nunca)
MAP(sec, f_sec_, NULL, f_nunca)
MAP(csc, f_csc_, NULL, f_nunca)
MAP(cot, f_cot_, NULL, f_nunca)
MAP(grados, f_deg_, NULL, f_nunca)
MAP(radianes, f_rad_, NULL, f_nunca)

BI(abs)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "abs");
    valor_t *r = v_mat(m, x->f, x->c, 0);
    for (int k = 0; k < N_(x); k++) r->re[k] = x->im ? hypot(x->re[k], x->im[k]) : fabs(x->re[k]);
    RET(r);
}
BI(real) { NOUSO; valor_t *x = num_arg(m, a[0], "real"); valor_t *r = v_mat(m, x->f, x->c, 0); memcpy(r->re, x->re, sizeof(double) * N_(x)); RET(r); }
BI(imag) { NOUSO; valor_t *x = num_arg(m, a[0], "imag"); valor_t *r = v_mat(m, x->f, x->c, 0); if (x->im) memcpy(r->re, x->im, sizeof(double) * N_(x)); RET(r); }
BI(conj) { NOUSO; valor_t *x = num_arg(m, a[0], "conj"); valor_t *r = v_copia(m, x); if (r->im) for (int k = 0; k < N_(r); k++) r->im[k] = -r->im[k]; RET(r); }
BI(angle)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "angle");
    valor_t *r = v_mat(m, x->f, x->c, 0);
    for (int k = 0; k < N_(x); k++) r->re[k] = atan2(x->im ? x->im[k] : 0, x->re[k]);
    RET(r);
}
BI(complex)
{
    NOUSO;
    valor_t *re = num_arg(m, a[0], "complex"), *im = num_arg(m, a[1], "complex");
    valor_t *i1 = op_elemental(m, 'm', im, v_cplx(m, 0, 1));
    RET(op_elemental(m, '+', re, i1));
}
BI(atan)
{
    if (na == 2) {
        valor_t *y = num_arg(m, a[0], "atan"), *x = num_arg(m, a[1], "atan");
        int f = N_(y) >= N_(x) ? y->f : x->f, c = N_(y) >= N_(x) ? y->c : x->c;
        valor_t *r = v_mat(m, f, c, 0);
        for (int k = 0; k < f * c; k++) r->re[k] = atan2(y->re[N_(y) == 1 ? 0 : k], x->re[N_(x) == 1 ? 0 : k]);
        RET(r);
    }
    return bi_atan1(m, na, a, nout, out);
}

/* funciones de dos argumentos elemento a elemento */
static valor_t *mapa2(motor_t *m, valor_t *x, valor_t *y, double (*f)(double, double), const char *q)
{
    num_arg(m, x, q); num_arg(m, y, q);
    v_exigir_real(m, x, q); v_exigir_real(m, y, q);
    int nx = N_(x), ny = N_(y);
    if (nx != 1 && ny != 1 && (x->f != y->f || x->c != y->c)) m_error(m, "%s: dimensiones incompatibles (%s y %s)", q, v_dim(m, x), v_dim(m, y));
    valor_t *g = nx >= ny ? x : y;
    valor_t *r = v_mat(m, g->f, g->c, 0);
    for (int k = 0; k < N_(g); k++) r->re[k] = f(x->re[nx == 1 ? 0 : k], y->re[ny == 1 ? 0 : k]);
    return r;
}
static double f_modulo(double x, double y) { if (y == 0) return x; return x - y * trunc(x / y); }
static double f_pmodulo(double x, double y) { if (y == 0) return x; double r = fmod(x, y); if (r < 0) r += fabs(y); return r; }
static double f_hypot2(double x, double y) { return hypot(x, y); }
static double f_atan2(double y, double x) { return atan2(y, x); }
static double mcd(double x, double y)
{
    x = fabs(x); y = fabs(y);
    if (!isfinite(x) || !isfinite(y)) return NAN;
    for (int i = 0; y != 0 && i < 2000; i++) { double t = fmod(x, y); x = y; y = t; }
    return x;
}
static double f_gcd(double x, double y) { return mcd(x, y); }
static double f_lcm(double x, double y) { double g = mcd(x, y); return g != 0 ? fabs(x / g * y) : 0; }
static double f_nck(double n, double k)
{
    if (k < 0 || k > n) return 0;
    if (k > n - k) k = n - k;
    double r = 1;
    for (int i = 1; i <= (int)k; i++) r = r * (n - k + i) / i;
    return round(r);
}
BI(modulo) { NOUSO; RET(mapa2(m, a[0], a[1], f_modulo, "modulo")); }
BI(pmodulo) { NOUSO; RET(mapa2(m, a[0], a[1], f_pmodulo, "pmodulo")); }
BI(hypot) { NOUSO; RET(mapa2(m, a[0], a[1], f_hypot2, "hypot")); }
BI(atan2) { NOUSO; RET(mapa2(m, a[0], a[1], f_atan2, "atan2")); }
BI(gcd) { NOUSO; RET(mapa2(m, a[0], a[1], f_gcd, "gcd")); }
BI(lcm) { NOUSO; RET(mapa2(m, a[0], a[1], f_lcm, "lcm")); }
BI(nchoosek) { NOUSO; RET(mapa2(m, a[0], a[1], f_nck, "nchoosek")); }
BI(power) { NOUSO; RET(op_binaria(m, 'p', a[0], a[1])); }

static double f_fact(double n)
{
    if (n < 0 || n != floor(n)) return NAN;
    if (n > 170) return INFINITY;
    double r = 1;
    for (int i = 2; i <= (int)n; i++) r *= i;
    return r;
}
BI(factorial) { NOUSO; RET(mapa(m, a[0], f_fact, NULL, f_nunca, "factorial")); }

static int es_primo(double x)
{
    if (!(x >= 2) || x != floor(x) || x > 9e15) return 0;
    if (x < 4) return 1;
    if (fmod(x, 2) == 0) return 0;
    for (double d = 3; d * d <= x; d += 2) if (fmod(x, d) == 0) return 0;
    return 1;
}
BI(isprime)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "isprime");
    valor_t *r = v_mat(m, x->f, x->c, 0);
    for (int k = 0; k < N_(x); k++) r->re[k] = es_primo(x->re[k]);
    r->es_bool = 1;
    RET(r);
}
BI(primes)
{
    NOUSO;
    double n = v_escalar(m, a[0], "primes");
    if (n > 20000000) m_error(m, "primes: el límite máximo es 20000000");
    if (n != n) m_error(m, "primes: el límite no es un número");
    int N = n < 2 ? 0 : (int)n;
    char *c = m_alloc(m, N + 2);
    int cnt = 0;
    for (int i = 2; i <= N; i++) { if (!c[i]) { cnt++; for (long j = (long)i * i; j <= N; j += i) c[j] = 1; } }
    valor_t *r = v_mat(m, 1, cnt, 0);
    int q = 0;
    for (int i = 2; i <= N; i++) if (!c[i]) r->re[q++] = i;
    RET(r);
}
BI(factor)
{
    NOUSO;
    double n = v_escalar(m, a[0], "factor");
    if (n < 2 || n != floor(n) || n > 9e15) m_error(m, "factor: se esperaba un entero entre 2 y 9e15");
    double fs[64];
    int c = 0;
    for (double d = 2; d * d <= n && c < 60; d += d == 2 ? 1 : 2) while (fmod(n, d) == 0) { fs[c++] = d; n /= d; }
    if (n > 1) fs[c++] = n;
    valor_t *r = v_mat(m, 1, c, 0);
    memcpy(r->re, fs, sizeof(double) * c);
    RET(r);
}

/* ======================================================================= (2) construcción y forma de matrices */

static void dims_arg(motor_t *m, int na, valor_t **a, int *f, int *c, const char *q)
{
    if (na == 0) { *f = *c = 1; return; }
    if (na == 1 && N_(a[0]) == 2 && a[0]->tipo == V_MAT && (a[0]->f == 1 || a[0]->c == 1)) { *f = (int)a[0]->re[0]; *c = (int)a[0]->re[1]; }
    else if (na == 1 && a[0]->tipo == V_MAT && N_(a[0]) != 1) { *f = a[0]->f; *c = a[0]->c; }
    else if (na == 1) { *f = *c = v_entero(m, a[0], q); }
    else { *f = v_entero(m, a[0], q); *c = v_entero(m, a[1], q); }
    if (*f < 0 || *c < 0) m_error(m, "%s: las dimensiones no pueden ser negativas", q);
}
BI(zeros) { NOUSO; int f, c; dims_arg(m, na, a, &f, &c, "zeros"); RET(v_mat(m, f, c, 0)); }
BI(ones) { NOUSO; int f, c; dims_arg(m, na, a, &f, &c, "ones"); valor_t *r = v_mat(m, f, c, 0); for (int k = 0; k < f * c; k++) r->re[k] = 1; RET(r); }
BI(eye) { NOUSO; int f, c; dims_arg(m, na, a, &f, &c, "eye"); valor_t *r = v_mat(m, f, c, 0); for (int i = 0; i < f && i < c; i++) r->re[i + i * f] = 1; RET(r); }

static double aleatorio(motor_t *m)
{
    unsigned long long s = m->estado_rand;
    s ^= s << 13; s ^= s >> 7; s ^= s << 17;      /* xorshift64: solo desplazamientos, sin división de 64 bits */
    m->estado_rand = s;
    return (double)(long long)(s >> 11) * (1.0 / 9007199254740992.0);
}
BI(rand)
{
    NOUSO;
    if (na >= 1 && a[0]->tipo == V_STR) {
        if (!strcmp(a[0]->txt, "seed") && na == 2) { unsigned s = (unsigned)v_escalar(m, a[1], "rand"); m->estado_rand = 0x9E3779B97F4A7C15ULL ^ ((unsigned long long)s * 0x85EBCA6Bu + 1); for (int i = 0; i < 20; i++) aleatorio(m); return 0; }
        m_error(m, "rand: opción desconocida «%s» (use rand(\"seed\", n))", a[0]->txt);
    }
    int f, c;
    dims_arg(m, na, a, &f, &c, "rand");
    valor_t *r = v_mat(m, f, c, 0);
    for (int k = 0; k < f * c; k++) r->re[k] = aleatorio(m);
    RET(r);
}
BI(randn)
{
    NOUSO;
    int f, c;
    dims_arg(m, na, a, &f, &c, "randn");
    valor_t *r = v_mat(m, f, c, 0);
    for (int k = 0; k < f * c; k++) { double u1 = aleatorio(m) + 1e-300, u2 = aleatorio(m); r->re[k] = sqrt(-2 * log(u1)) * cos(2 * M_PI * u2); }
    RET(r);
}
BI(linspace)
{
    NOUSO;
    double x0 = v_escalar(m, a[0], "linspace"), x1 = v_escalar(m, a[1], "linspace");
    int n = na > 2 ? v_entero(m, a[2], "linspace") : 100;
    if (n < 1) m_error(m, "linspace: n debe ser al menos 1");
    valor_t *r = v_mat(m, 1, n, 0);
    for (int i = 0; i < n; i++) r->re[i] = n == 1 ? x1 : x0 + (x1 - x0) * i / (n - 1);
    RET(r);
}
BI(logspace)
{
    NOUSO;
    double x0 = v_escalar(m, a[0], "logspace"), x1 = v_escalar(m, a[1], "logspace");
    int n = na > 2 ? v_entero(m, a[2], "logspace") : 50;
    if (n < 1) m_error(m, "logspace: n debe ser al menos 1");
    valor_t *r = v_mat(m, 1, n, 0);
    for (int i = 0; i < n; i++) r->re[i] = pow(10, n == 1 ? x1 : x0 + (x1 - x0) * i / (n - 1));
    RET(r);
}
BI(size)
{
    NOUSO;
    valor_t *x = a[0];
    int f = x->f, c = x->c;
    if (x->tipo != V_MAT) { f = 1; c = 1; }
    if (na == 2) {
        if (a[1]->tipo == V_STR) {
            const char *t = a[1]->txt;
            if (!strcmp(t, "r")) RET(v_real(m, f));
            if (!strcmp(t, "c")) RET(v_real(m, c));
            if (!strcmp(t, "*")) RET(v_real(m, f * c));
            m_error(m, "size: opción «%s» no válida (use 1, 2, \"r\", \"c\" o \"*\")", t);
        }
        int d = v_entero(m, a[1], "size");
        if (d == 1) RET(v_real(m, f));
        if (d == 2) RET(v_real(m, c));
        RET(v_real(m, 1));
    }
    if (nout >= 2) { out[0] = v_real(m, f); out[1] = v_real(m, c); return 2; }
    valor_t *r = v_mat(m, 1, 2, 0);
    r->re[0] = f; r->re[1] = c;
    RET(r);
}
BI(length) { NOUSO; valor_t *x = a[0]; if (x->tipo != V_MAT) RET(v_real(m, (double)strlen(x->txt))); RET(v_real(m, x->f > x->c ? x->f : x->c)); }
BI(numel) { NOUSO; if (a[0]->tipo != V_MAT) RET(v_real(m, (double)strlen(a[0]->txt))); RET(v_real(m, N_(a[0]))); }
BI(isempty) { NOUSO; RET(v_bool(m, a[0]->tipo == V_MAT && N_(a[0]) == 0)); }
BI(isreal) { NOUSO; RET(v_bool(m, a[0]->tipo == V_MAT && a[0]->im == NULL)); }
BI(isnan) { NOUSO; valor_t *x = num_arg(m, a[0], "isnan"); valor_t *r = v_mat(m, x->f, x->c, 0); for (int k = 0; k < N_(x); k++) r->re[k] = x->re[k] != x->re[k]; r->es_bool = 1; RET(r); }
BI(isinf) { NOUSO; valor_t *x = num_arg(m, a[0], "isinf"); valor_t *r = v_mat(m, x->f, x->c, 0); for (int k = 0; k < N_(x); k++) r->re[k] = isinf(x->re[k]); r->es_bool = 1; RET(r); }
BI(bool2s) { NOUSO; valor_t *r = v_copia(m, num_arg(m, a[0], "bool2s")); r->es_bool = 0; RET(r); }

BI(matrix)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "matrix");
    int f, c;
    if (na == 2) {
        num_arg(m, a[1], "matrix");
        if (N_(a[1]) < 1) m_error(m, "matrix: faltan las dimensiones");
        f = (int)a[1]->re[0]; c = N_(a[1]) > 1 ? (int)a[1]->re[1] : 1;
    } else { f = v_entero(m, a[1], "matrix"); c = v_entero(m, a[2], "matrix"); }
    if (f == -1 && c > 0) f = N_(x) / c;
    if (c == -1 && f > 0) c = N_(x) / f;
    if (f * c != N_(x)) m_error(m, "matrix: no se puede dar forma %dx%d a %d elementos", f, c, N_(x));
    valor_t *r = v_copia(m, x);
    r->f = f; r->c = c;
    RET(r);
}
BI(diag)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "diag");
    int k = na > 1 ? v_entero(m, a[1], "diag") : 0;
    if (x->f == 1 || x->c == 1) {
        int n = N_(x), d = n + abs(k);
        valor_t *r = v_mat(m, d, d, x->im != NULL);
        for (int i = 0; i < n; i++) { int rr = k >= 0 ? i : i - k, cc = k >= 0 ? i + k : i; r->re[rr + cc * d] = x->re[i]; if (x->im) r->im[rr + cc * d] = x->im[i]; }
        RET(r);
    }
    int n = 0;
    for (int i = 0; i < x->f; i++) { int j = i + k; if (j >= 0 && j < x->c) n++; }
    valor_t *r = v_mat(m, n, 1, x->im != NULL);
    int q = 0;
    for (int i = 0; i < x->f; i++) { int j = i + k; if (j >= 0 && j < x->c) { r->re[q] = x->re[i + j * x->f]; if (x->im) r->im[q] = x->im[i + j * x->f]; q++; } }
    RET(r);
}
static valor_t *triangular(motor_t *m, valor_t *x, int k, int sup)
{
    valor_t *r = v_copia(m, x);
    for (int j = 0; j < x->c; j++) for (int i = 0; i < x->f; i++) if (sup ? (j - i < k) : (j - i > k)) { r->re[i + j * x->f] = 0; if (r->im) r->im[i + j * x->f] = 0; }
    return r;
}
BI(triu) { NOUSO; RET(triangular(m, num_arg(m, a[0], "triu"), na > 1 ? v_entero(m, a[1], "triu") : 0, 1)); }
BI(tril) { NOUSO; RET(triangular(m, num_arg(m, a[0], "tril"), na > 1 ? v_entero(m, a[1], "tril") : 0, 0)); }
BI(repmat)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "repmat");
    int rf = v_entero(m, a[1], "repmat"), rc = na > 2 ? v_entero(m, a[2], "repmat") : rf;
    if (rf < 0 || rc < 0) m_error(m, "repmat: las repeticiones no pueden ser negativas");
    valor_t *r = v_mat(m, x->f * rf, x->c * rc, x->im != NULL);
    for (int bj = 0; bj < rc; bj++) for (int bi = 0; bi < rf; bi++) for (int j = 0; j < x->c; j++) for (int i = 0; i < x->f; i++) {
        int d = (bi * x->f + i) + (bj * x->c + j) * r->f;
        r->re[d] = x->re[i + j * x->f]; if (x->im) r->im[d] = x->im[i + j * x->f];
    }
    RET(r);
}
BI(fliplr) { NOUSO; valor_t *x = num_arg(m, a[0], "fliplr"); valor_t *r = v_copia(m, x); for (int j = 0; j < x->c; j++) memcpy(r->re + j * x->f, x->re + (x->c - 1 - j) * x->f, sizeof(double) * x->f); if (x->im) for (int j = 0; j < x->c; j++) memcpy(r->im + j * x->f, x->im + (x->c - 1 - j) * x->f, sizeof(double) * x->f); RET(r); }
BI(flipud) { NOUSO; valor_t *x = num_arg(m, a[0], "flipud"); valor_t *r = v_copia(m, x); for (int j = 0; j < x->c; j++) for (int i = 0; i < x->f; i++) { r->re[i + j * x->f] = x->re[(x->f - 1 - i) + j * x->f]; if (x->im) r->im[i + j * x->f] = x->im[(x->f - 1 - i) + j * x->f]; } RET(r); }
BI(transpose) { NOUSO; RET(v_transp(m, num_arg(m, a[0], "transpose"), 0)); }

/* ======================================================================= (3) reducciones y estadística */

/* dim: 0 todo, 1 por columnas (resultado fila), 2 por filas (resultado columna) */
static int dim_arg(motor_t *m, int na, valor_t **a, int pos, const char *q)
{
    if (na <= pos) return 0;
    valor_t *d = a[pos];
    if (d->tipo == V_STR) {
        if (!strcmp(d->txt, "r")) return 1;
        if (!strcmp(d->txt, "c")) return 2;
        if (!strcmp(d->txt, "*")) return 0;
        m_error(m, "%s: la dimensión debe ser 1, 2, \"r\" o \"c\"", q);
    }
    int v = v_entero(m, d, q);
    if (v < 0 || v > 2) m_error(m, "%s: la dimensión debe ser 1 o 2", q);
    return v;
}

typedef double (*seg_f)(const double *s, int n, int *idx);
static valor_t *reducir(motor_t *m, valor_t *x, int dim, seg_f f, valor_t **indices, const char *q)
{
    num_arg(m, x, q);
    v_exigir_real(m, x, q);
    if (N_(x) == 0) m_error(m, "%s: la matriz está vacía", q);
    int nseg = dim == 0 ? 1 : dim == 1 ? x->c : x->f;
    int largo = dim == 0 ? N_(x) : dim == 1 ? x->f : x->c;
    valor_t *r = dim == 0 ? v_mat(m, 1, 1, 0) : dim == 1 ? v_mat(m, 1, x->c, 0) : v_mat(m, x->f, 1, 0);
    valor_t *ri = NULL;
    if (indices) { ri = v_mat(m, r->f, r->c, 0); *indices = ri; }
    double *seg = m_alloc(m, sizeof(double) * (largo + 1));
    for (int s = 0; s < nseg; s++) {
        for (int k = 0; k < largo; k++) seg[k] = dim == 0 ? x->re[k] : dim == 1 ? x->re[k + s * x->f] : x->re[s + k * x->f];
        int idx = 0;
        r->re[s] = f(seg, largo, &idx);
        if (ri) ri->re[s] = idx + 1;
    }
    return r;
}
static double s_sum(const double *s, int n, int *i) { (void)i; double r = 0; for (int k = 0; k < n; k++) r += s[k]; return r; }
static double s_prod(const double *s, int n, int *i) { (void)i; double r = 1; for (int k = 0; k < n; k++) r *= s[k]; return r; }
static double s_mean(const double *s, int n, int *i) { return s_sum(s, n, i) / n; }
static double s_max(const double *s, int n, int *i) { int b = 0; for (int k = 1; k < n; k++) if (s[k] > s[b] || (s[b] != s[b] && s[k] == s[k])) b = k; *i = b; return s[b]; }
static double s_min(const double *s, int n, int *i) { int b = 0; for (int k = 1; k < n; k++) if (s[k] < s[b] || (s[b] != s[b] && s[k] == s[k])) b = k; *i = b; return s[b]; }
static double s_var(const double *s, int n, int *i) { (void)i; if (n < 2) return 0; double mu = s_mean(s, n, i), q = 0; for (int k = 0; k < n; k++) q += (s[k] - mu) * (s[k] - mu); return q / (n - 1); }
static double s_std(const double *s, int n, int *i) { return sqrt(s_var(s, n, i)); }
static void ordenar_dbl(double *v, int n)
{
    /* inserción para pocos, y mezcla para muchos */
    if (n < 2) return;
    double *t = malloc(sizeof(double) * n);
    if (!t) { for (int i = 1; i < n; i++) { double x = v[i]; int j = i - 1; while (j >= 0 && v[j] > x) { v[j + 1] = v[j]; j--; } v[j + 1] = x; } return; }
    for (int w = 1; w < n; w *= 2) {
        for (int i = 0; i < n; i += 2 * w) {
            int mid = i + w < n ? i + w : n, hi = i + 2 * w < n ? i + 2 * w : n, p = i, q = mid, k = i;
            while (p < mid && q < hi) t[k++] = v[p] <= v[q] ? v[p++] : v[q++];
            while (p < mid) t[k++] = v[p++];
            while (q < hi) t[k++] = v[q++];
        }
        memcpy(v, t, sizeof(double) * n);
    }
    free(t);
}
static double s_med(const double *s, int n, int *i)
{
    (void)i;
    double *t = malloc(sizeof(double) * n);
    if (!t) return NAN;
    memcpy(t, s, sizeof(double) * n);
    ordenar_dbl(t, n);
    double r = n % 2 ? t[n / 2] : (t[n / 2 - 1] + t[n / 2]) / 2;
    free(t);
    return r;
}

BI(sum)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "sum");
    int dim = dim_arg(m, na, a, 1, "sum");
    if (x->im) {
        if (dim != 0 && x->f != 1 && x->c != 1) m_error(m, "sum: con números complejos solo se admite la suma de todos los elementos");
        double sr = 0, si = 0;
        for (int k = 0; k < N_(x); k++) { sr += x->re[k]; si += x->im[k]; }
        RET(v_cplx(m, sr, si));
    }
    if (N_(x) == 0) RET(v_real(m, 0));
    RET(reducir(m, x, dim, s_sum, NULL, "sum"));
}
BI(prod)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "prod");
    int dim = dim_arg(m, na, a, 1, "prod");
    if (x->im) {
        c_t p = c_mk(1, 0);
        for (int k = 0; k < N_(x); k++) p = c_mul(p, el(x, k));
        RET(v_cplx(m, p.r, p.i));
    }
    if (N_(x) == 0) RET(v_real(m, 1));
    RET(reducir(m, x, dim, s_prod, NULL, "prod"));
}
BI(mean) { NOUSO; RET(reducir(m, a[0], dim_arg(m, na, a, 1, "mean"), s_mean, NULL, "mean")); }
BI(median) { NOUSO; RET(reducir(m, a[0], dim_arg(m, na, a, 1, "median"), s_med, NULL, "median")); }
BI(stdev) { NOUSO; RET(reducir(m, a[0], dim_arg(m, na, a, 1, "stdev"), s_std, NULL, "stdev")); }
BI(variance) { NOUSO; RET(reducir(m, a[0], dim_arg(m, na, a, 1, "variance"), s_var, NULL, "variance")); }

static int minmax(motor_t *m, int na, valor_t **a, int nout, valor_t **out, int es_max)
{
    const char *q = es_max ? "max" : "min";
    if (na == 2 && a[1]->tipo == V_MAT && a[0]->tipo == V_MAT) {
        valor_t *x = a[0], *y = a[1];
        v_exigir_real(m, x, q); v_exigir_real(m, y, q);
        int nx = N_(x), ny = N_(y);
        if (nx != 1 && ny != 1 && (x->f != y->f || x->c != y->c)) m_error(m, "%s: dimensiones incompatibles (%s y %s)", q, v_dim(m, x), v_dim(m, y));
        valor_t *g = nx >= ny ? x : y;
        valor_t *r = v_mat(m, g->f, g->c, 0);
        for (int k = 0; k < N_(g); k++) { double p = x->re[nx == 1 ? 0 : k], s = y->re[ny == 1 ? 0 : k]; r->re[k] = es_max ? (p > s ? p : s) : (p < s ? p : s); }
        RET(r);
    }
    valor_t *idx = NULL;
    valor_t *r = reducir(m, a[0], dim_arg(m, na, a, 1, q), es_max ? s_max : s_min, &idx, q);
    out[0] = r;
    if (nout >= 2) { out[1] = idx; return 2; }
    return 1;
}
BI(max) { return minmax(m, na, a, nout, out, 1); }
BI(min) { return minmax(m, na, a, nout, out, 0); }

static valor_t *acumular(motor_t *m, valor_t *x, int dim, int producto, const char *q)
{
    num_arg(m, x, q); v_exigir_real(m, x, q);
    valor_t *r = v_copia(m, x);
    r->es_bool = 0;
    if (dim == 0) dim = x->f == 1 ? 2 : 1;
    if (dim == 1) { for (int j = 0; j < x->c; j++) for (int i = 1; i < x->f; i++) r->re[i + j * x->f] = producto ? r->re[i - 1 + j * x->f] * r->re[i + j * x->f] : r->re[i - 1 + j * x->f] + r->re[i + j * x->f]; }
    else { for (int i = 0; i < x->f; i++) for (int j = 1; j < x->c; j++) r->re[i + j * x->f] = producto ? r->re[i + (j - 1) * x->f] * r->re[i + j * x->f] : r->re[i + (j - 1) * x->f] + r->re[i + j * x->f]; }
    return r;
}
BI(cumsum) { NOUSO; RET(acumular(m, a[0], dim_arg(m, na, a, 1, "cumsum"), 0, "cumsum")); }
BI(cumprod) { NOUSO; RET(acumular(m, a[0], dim_arg(m, na, a, 1, "cumprod"), 1, "cumprod")); }
BI(diff)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "diff");
    v_exigir_real(m, x, "diff");
    if (x->f == 1 || x->c == 1) {
        int n = N_(x);
        valor_t *r = x->f == 1 ? v_mat(m, 1, n > 0 ? n - 1 : 0, 0) : v_mat(m, n > 0 ? n - 1 : 0, 1, 0);
        for (int i = 0; i + 1 < n; i++) r->re[i] = x->re[i + 1] - x->re[i];
        RET(r);
    }
    valor_t *r = v_mat(m, x->f - 1, x->c, 0);
    for (int j = 0; j < x->c; j++) for (int i = 0; i + 1 < x->f; i++) r->re[i + j * r->f] = x->re[i + 1 + j * x->f] - x->re[i + j * x->f];
    RET(r);
}
BI(any) { NOUSO; valor_t *x = num_arg(m, a[0], "any"); for (int k = 0; k < N_(x); k++) if (x->re[k] != 0 || (x->im && x->im[k] != 0)) RET(v_bool(m, 1)); RET(v_bool(m, 0)); }
BI(all) { NOUSO; valor_t *x = num_arg(m, a[0], "all"); for (int k = 0; k < N_(x); k++) if (x->re[k] == 0 && (!x->im || x->im[k] == 0)) RET(v_bool(m, 0)); RET(v_bool(m, 1)); }

/* orden con índices (mezcla estable) */
static void mezcla_idx(const double *clave, int *idx, int n, int desc)
{
    int *t = malloc(sizeof(int) * n);
    if (!t) return;
    for (int w = 1; w < n; w *= 2) {
        for (int i = 0; i < n; i += 2 * w) {
            int mid = i + w < n ? i + w : n, hi = i + 2 * w < n ? i + 2 * w : n, p = i, q = mid, k = i;
            while (p < mid && q < hi) {
                double u = clave[idx[p]], v = clave[idx[q]];
                int toma_p = desc ? u >= v : u <= v;
                t[k++] = toma_p ? idx[p++] : idx[q++];
            }
            while (p < mid) t[k++] = idx[p++];
            while (q < hi) t[k++] = idx[q++];
        }
        memcpy(idx, t, sizeof(int) * n);
    }
    free(t);
}
BI(sort)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "sort");
    v_exigir_real(m, x, "sort");
    int desc = 1, dim = 0;     /* Scilab ordena de mayor a menor por omisión */
    for (int i = 1; i < na; i++) {
        if (a[i]->tipo == V_STR) {
            const char *t = a[i]->txt;
            if (!strcmp(t, "i") || !strcmp(t, "ascend") || !strcmp(t, "asc")) desc = 0;
            else if (!strcmp(t, "d") || !strcmp(t, "descend") || !strcmp(t, "desc")) desc = 1;
            else if (!strcmp(t, "r")) dim = 1;
            else if (!strcmp(t, "c")) dim = 2;
            else if (!strcmp(t, "g")) dim = 0;
            else m_error(m, "sort: opción «%s» desconocida (\"g\", \"r\", \"c\", \"i\", \"d\")", t);
        } else dim = v_entero(m, a[i], "sort");
    }
    valor_t *r = v_mat(m, x->f, x->c, 0), *ri = v_mat(m, x->f, x->c, 0);
    int nseg = dim == 0 ? 1 : dim == 1 ? x->c : x->f, largo = dim == 0 ? N_(x) : dim == 1 ? x->f : x->c;
    double *seg = m_alloc(m, sizeof(double) * (largo + 1));
    int *idx = m_alloc(m, sizeof(int) * (largo + 1));
    for (int s = 0; s < nseg; s++) {
        for (int k = 0; k < largo; k++) { seg[k] = dim == 0 ? x->re[k] : dim == 1 ? x->re[k + s * x->f] : x->re[s + k * x->f]; idx[k] = k; }
        mezcla_idx(seg, idx, largo, desc);
        for (int k = 0; k < largo; k++) {
            int d = dim == 0 ? k : dim == 1 ? k + s * x->f : s + k * x->f;
            r->re[d] = seg[idx[k]]; ri->re[d] = idx[k] + 1;
        }
    }
    out[0] = r;
    if (nout >= 2) { out[1] = ri; return 2; }
    return 1;
}
BI(unique)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "unique");
    v_exigir_real(m, x, "unique");
    int n = N_(x);
    double *t = m_alloc(m, sizeof(double) * (n + 1));
    memcpy(t, x->re, sizeof(double) * n);
    ordenar_dbl(t, n);
    int c = 0;
    for (int i = 0; i < n; i++) if (i == 0 || t[i] != t[i - 1]) t[c++] = t[i];
    valor_t *r = x->c == 1 && x->f != 1 ? v_mat(m, c, 1, 0) : v_mat(m, 1, c, 0);
    memcpy(r->re, t, sizeof(double) * c);
    RET(r);
}
BI(find)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "find");
    int cnt = 0;
    for (int k = 0; k < N_(x); k++) if (x->re[k] != 0 || (x->im && x->im[k] != 0)) cnt++;
    if (nout >= 2) {
        valor_t *ri = v_mat(m, 1, cnt, 0), *rj = v_mat(m, 1, cnt, 0);
        int q = 0;
        for (int k = 0; k < N_(x); k++) if (x->re[k] != 0) { ri->re[q] = k % x->f + 1; rj->re[q] = k / x->f + 1; q++; }
        out[0] = ri; out[1] = rj;
        return 2;
    }
    valor_t *r = x->c == 1 && x->f != 1 ? v_mat(m, cnt, 1, 0) : v_mat(m, 1, cnt, 0);
    int q = 0;
    for (int k = 0; k < N_(x); k++) if (x->re[k] != 0 || (x->im && x->im[k] != 0)) r->re[q++] = k + 1;
    RET(r);
}
BI(dot)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "dot"), *y = num_arg(m, a[1], "dot");
    v_exigir_real(m, x, "dot"); v_exigir_real(m, y, "dot");
    if (N_(x) != N_(y)) m_error(m, "dot: los vectores deben tener la misma longitud (%d y %d)", N_(x), N_(y));
    double s = 0;
    for (int k = 0; k < N_(x); k++) s += x->re[k] * y->re[k];
    RET(v_real(m, s));
}
BI(cross)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "cross"), *y = num_arg(m, a[1], "cross");
    if (N_(x) != 3 || N_(y) != 3) m_error(m, "cross: se necesitan dos vectores de 3 componentes");
    valor_t *r = v_mat(m, x->f, x->c, 0);
    r->re[0] = x->re[1] * y->re[2] - x->re[2] * y->re[1];
    r->re[1] = x->re[2] * y->re[0] - x->re[0] * y->re[2];
    r->re[2] = x->re[0] * y->re[1] - x->re[1] * y->re[0];
    RET(r);
}
BI(trapz)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "trapz");
    valor_t *y = na > 1 ? num_arg(m, a[1], "trapz") : NULL;
    int n = N_(x);
    if (y && N_(y) != n) m_error(m, "trapz: x e y deben tener la misma longitud (%d y %d)", n, N_(y));
    double s = 0;
    for (int i = 0; i + 1 < n; i++) s += y ? (x->re[i + 1] - x->re[i]) * (y->re[i] + y->re[i + 1]) / 2 : (x->re[i] + x->re[i + 1]) / 2;
    RET(v_real(m, s));
}
BI(correl)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "correl"), *y = num_arg(m, a[1], "correl");
    int n = N_(x);
    if (n != N_(y) || n < 2) m_error(m, "correl: se necesitan dos series de la misma longitud (al menos 2)");
    int i = 0;
    double mx = s_mean(x->re, n, &i), my = s_mean(y->re, n, &i), sxy = 0, sxx = 0, syy = 0;
    for (int k = 0; k < n; k++) { sxy += (x->re[k] - mx) * (y->re[k] - my); sxx += (x->re[k] - mx) * (x->re[k] - mx); syy += (y->re[k] - my) * (y->re[k] - my); }
    RET(v_real(m, sxy / sqrt(sxx * syy)));
}
BI(cov)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "cov"), *y = num_arg(m, a[1], "cov");
    int n = N_(x);
    if (n != N_(y) || n < 2) m_error(m, "cov: se necesitan dos series de la misma longitud (al menos 2)");
    int i = 0;
    double mx = s_mean(x->re, n, &i), my = s_mean(y->re, n, &i), sxy = 0;
    for (int k = 0; k < n; k++) sxy += (x->re[k] - mx) * (y->re[k] - my);
    RET(v_real(m, sxy / (n - 1)));
}

/* ======================================================================= (4) álgebra lineal */

static void cuadrada(motor_t *m, valor_t *x, const char *q)
{
    num_arg(m, x, q); v_exigir_real(m, x, q);
    if (x->f != x->c) m_error(m, "%s: la matriz debe ser cuadrada (es %s)", q, v_dim(m, x));
}
BI(det) { NOUSO; valor_t *x = a[0]; cuadrada(m, x, "det"); RET(v_real(m, num_det(v_a_filas(m, x), x->f))); }
BI(trace) { NOUSO; valor_t *x = num_arg(m, a[0], "trace"); if (x->f != x->c) m_error(m, "trace: la matriz debe ser cuadrada (es %s)", v_dim(m, x)); double s = 0, si = 0; for (int i = 0; i < x->f; i++) { s += x->re[i + i * x->f]; if (x->im) si += x->im[i + i * x->f]; } RET(v_cplx(m, s, si)); }
BI(inv)
{
    NOUSO;
    valor_t *x = a[0];
    cuadrada(m, x, "inv");
    double *r = m_alloc(m, sizeof(double) * (N_(x) + 1));
    if (num_inversa(v_a_filas(m, x), x->f, r) != NUM_OK) m_error(m, "inv: la matriz es singular (su determinante es 0): no tiene inversa");
    RET(v_desde_filas(m, r, x->f, x->f));
}
BI(rank) { NOUSO; valor_t *x = num_arg(m, a[0], "rank"); v_exigir_real(m, x, "rank"); RET(v_real(m, num_rango(v_a_filas(m, x), x->f, x->c))); }
BI(pinv)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "pinv");
    v_exigir_real(m, x, "pinv");
    int f = x->f, c = x->c, p = f < c ? f : c;
    double *A = v_a_filas(m, x), *U = m_alloc(m, sizeof(double) * (f * p + 1)), *S = m_alloc(m, sizeof(double) * (p + 1)), *V = m_alloc(m, sizeof(double) * (c * p + 1));
    if (num_svd(A, f, c, U, S, V) != NUM_OK) m_error(m, "pinv: la descomposición no converge");
    double tol = (f > c ? f : c) * (p ? S[0] : 0) * 2.2e-16;
    double *R = m_alloc(m, sizeof(double) * (c * f + 1));
    for (int i = 0; i < c; i++) for (int j = 0; j < f; j++) { double s = 0; for (int k = 0; k < p; k++) if (S[k] > tol) s += V[i * p + k] * U[j * p + k] / S[k]; R[i * f + j] = s; }
    RET(v_desde_filas(m, R, c, f));
}
BI(cond)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "cond");
    v_exigir_real(m, x, "cond");
    int f = x->f, c = x->c, p = f < c ? f : c;
    double *U = m_alloc(m, sizeof(double) * (f * p + 1)), *S = m_alloc(m, sizeof(double) * (p + 1)), *V = m_alloc(m, sizeof(double) * (c * p + 1));
    if (num_svd(v_a_filas(m, x), f, c, U, S, V) != NUM_OK) m_error(m, "cond: la descomposición no converge");
    RET(v_real(m, S[p - 1] == 0 ? INFINITY : S[0] / S[p - 1]));
}
BI(svd)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "svd");
    v_exigir_real(m, x, "svd");
    int f = x->f, c = x->c, p = f < c ? f : c;
    double *U = m_alloc(m, sizeof(double) * (f * p + 1)), *S = m_alloc(m, sizeof(double) * (p + 1)), *V = m_alloc(m, sizeof(double) * (c * p + 1));
    if (num_svd(v_a_filas(m, x), f, c, U, S, V) != NUM_OK) m_error(m, "svd: la descomposición no converge");
    if (nout <= 1) { valor_t *r = v_mat(m, p, 1, 0); memcpy(r->re, S, sizeof(double) * p); RET(r); }
    valor_t *D = v_mat(m, p, p, 0);
    for (int i = 0; i < p; i++) D->re[i + i * p] = S[i];
    out[0] = v_desde_filas(m, U, f, p); out[1] = D; out[2] = v_desde_filas(m, V, c, p);
    return 3;
}
BI(qr)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "qr");
    v_exigir_real(m, x, "qr");
    double *Q = m_alloc(m, sizeof(double) * (x->f * x->f + 1)), *R = m_alloc(m, sizeof(double) * (N_(x) + 1));
    num_qr(v_a_filas(m, x), x->f, x->c, Q, R);
    out[0] = v_desde_filas(m, Q, x->f, x->f); out[1] = v_desde_filas(m, R, x->f, x->c);
    return 2;
}
BI(lu)
{
    NOUSO;
    valor_t *x = a[0];
    cuadrada(m, x, "lu");
    int n = x->f;
    double *A = v_a_filas(m, x);
    int *piv = m_alloc(m, sizeof(int) * (n + 1));
    if (num_lu(A, n, piv, NULL) != NUM_OK) m_error(m, "lu: la matriz es singular");
    double *L = m_alloc(m, sizeof(double) * (n * n + 1)), *U = m_alloc(m, sizeof(double) * (n * n + 1)), *P = m_alloc(m, sizeof(double) * (n * n + 1));
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) { L[i * n + j] = i == j ? 1 : (j < i ? A[i * n + j] : 0); U[i * n + j] = j >= i ? A[i * n + j] : 0; }
    int *perm = m_alloc(m, sizeof(int) * (n + 1));
    for (int i = 0; i < n; i++) perm[i] = i;
    for (int k = 0; k < n; k++) { int t = perm[k]; perm[k] = perm[piv[k]]; perm[piv[k]] = t; }
    for (int i = 0; i < n; i++) P[i * n + perm[i]] = 1;
    out[0] = v_desde_filas(m, L, n, n); out[1] = v_desde_filas(m, U, n, n); out[2] = v_desde_filas(m, P, n, n);
    return 3;
}
BI(norm)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "norm");
    double p = 2;
    int inf = 0, fro = 0;
    if (na > 1) {
        if (a[1]->tipo == V_STR) { if (!strcmp(a[1]->txt, "inf") || !strcmp(a[1]->txt, "Inf")) inf = 1; else if (!strcmp(a[1]->txt, "fro")) fro = 1; else m_error(m, "norm: tipo de norma «%s» desconocido", a[1]->txt); }
        else { p = v_escalar(m, a[1], "norm"); if (isinf(p)) inf = 1; }
    }
    if (x->f == 1 || x->c == 1 || fro) {
        double s = 0, mx = 0;
        for (int k = 0; k < N_(x); k++) {
            double v = x->im ? hypot(x->re[k], x->im[k]) : fabs(x->re[k]);
            if (v > mx) mx = v;
            if (fro || p == 2) s += v * v; else if (p == 1) s += v; else s += pow(v, p);
        }
        if (inf) RET(v_real(m, mx));
        if (fro || p == 2) RET(v_real(m, sqrt(s)));
        if (p == 1) RET(v_real(m, s));
        RET(v_real(m, pow(s, 1 / p)));
    }
    v_exigir_real(m, x, "norm");
    if (inf || p == 1) {
        double mx = 0;
        for (int i = 0; i < (inf ? x->f : x->c); i++) { double s = 0; for (int j = 0; j < (inf ? x->c : x->f); j++) s += fabs(inf ? x->re[i + j * x->f] : x->re[j + i * x->f]); if (s > mx) mx = s; }
        RET(v_real(m, mx));
    }
    int f = x->f, c = x->c, q = f < c ? f : c;
    double *U = m_alloc(m, sizeof(double) * (f * q + 1)), *S = m_alloc(m, sizeof(double) * (q + 1)), *V = m_alloc(m, sizeof(double) * (c * q + 1));
    if (num_svd(v_a_filas(m, x), f, c, U, S, V) != NUM_OK) m_error(m, "norm: no converge");
    RET(v_real(m, S[0]));
}
BI(spec)
{
    NOUSO;
    valor_t *x = a[0];
    cuadrada(m, x, "spec");
    int n = x->f;
    double *A = v_a_filas(m, x);
    if (n == 0) RET(v_vacio(m));
    if (nout >= 2) {
        double *val = m_alloc(m, sizeof(double) * (n + 1)), *vec = m_alloc(m, sizeof(double) * (n * n + 1));
        if (num_es_simetrica(A, n)) {
            if (num_autosimetrica(A, n, val, vec) != NUM_OK) m_error(m, "spec: no converge");
        } else {
            double *wr = m_alloc(m, sizeof(double) * (n + 1)), *wi = m_alloc(m, sizeof(double) * (n + 1));
            if (num_autovalores(A, n, wr, wi) != NUM_OK) m_error(m, "spec: no converge");
            for (int i = 0; i < n; i++) if (wi[i] != 0) m_error(m, "spec: autovectores de matrices con autovalores complejos no disponibles (use spec(A) para los autovalores)");
            for (int k = 0; k < n; k++) {
                double *B = m_alloc(m, sizeof(double) * (n * n + 1)), *U = m_alloc(m, sizeof(double) * (n * n + 1)), *S = m_alloc(m, sizeof(double) * (n + 1)), *V = m_alloc(m, sizeof(double) * (n * n + 1));
                memcpy(B, A, sizeof(double) * n * n);
                for (int i = 0; i < n; i++) B[i * n + i] -= wr[k];
                if (num_svd(B, n, n, U, S, V) != NUM_OK) m_error(m, "spec: no converge");
                double nr = 0;
                for (int i = 0; i < n; i++) { vec[i * n + k] = V[i * n + (n - 1)]; nr += vec[i * n + k] * vec[i * n + k]; }
                nr = sqrt(nr);
                for (int i = 0; i < n; i++) vec[i * n + k] /= nr;
                val[k] = wr[k];
            }
        }
        valor_t *D = v_mat(m, n, n, 0);
        for (int i = 0; i < n; i++) D->re[i + i * n] = val[i];
        out[0] = v_desde_filas(m, vec, n, n); out[1] = D;
        return 2;
    }
    double *wr = m_alloc(m, sizeof(double) * (n + 1)), *wi = m_alloc(m, sizeof(double) * (n + 1));
    if (num_autovalores(A, n, wr, wi) != NUM_OK) m_error(m, "spec: el cálculo no converge");
    int cplx = 0;
    for (int i = 0; i < n; i++) if (wi[i] != 0) cplx = 1;
    valor_t *r = v_mat(m, n, 1, cplx);
    for (int i = 0; i < n; i++) { r->re[i] = wr[i]; if (cplx) r->im[i] = wi[i]; }
    RET(r);
}

/* ======================================================================= (5) polinomios (coeficientes de mayor a menor grado) */

BI(roots)
{
    NOUSO;
    valor_t *p = num_arg(m, a[0], "roots");
    v_exigir_real(m, p, "roots");
    int n = N_(p);
    if (n < 2) RET(v_vacio(m));
    int ini = 0;
    while (ini < n && p->re[ini] == 0) ini++;
    if (ini >= n - 1) RET(v_vacio(m));
    double *wr = m_alloc(m, sizeof(double) * n), *wi = m_alloc(m, sizeof(double) * n);
    if (num_raices(p->re, n, wr, wi) != NUM_OK) m_error(m, "roots: el cálculo de las raíces no converge");
    int g = n - ini - 1, cplx = 0;
    /* las raíces en cero que se quitaron al final también cuentan */
    int fin = n;
    while (fin > ini && p->re[fin - 1] == 0) fin--;
    g = (fin - ini - 1) + (n - fin);
    for (int i = 0; i < g; i++) if (wi[i] != 0) cplx = 1;
    valor_t *r = v_mat(m, g, 1, cplx);
    for (int i = 0; i < g; i++) { r->re[i] = wr[i]; if (cplx) r->im[i] = wi[i]; }
    RET(r);
}
BI(poly)
{
    NOUSO;
    valor_t *r = num_arg(m, a[0], "poly");
    valor_t *raices = r;
    if (r->f == r->c && r->f > 1) {      /* polinomio característico */
        int n = r->f;
        double *wr = m_alloc(m, sizeof(double) * n), *wi = m_alloc(m, sizeof(double) * n);
        v_exigir_real(m, r, "poly");
        if (num_autovalores(v_a_filas(m, r), n, wr, wi) != NUM_OK) m_error(m, "poly: no converge");
        raices = v_mat(m, n, 1, 1);
        memcpy(raices->re, wr, sizeof(double) * n); memcpy(raices->im, wi, sizeof(double) * n);
    }
    int n = N_(raices);
    c_t *c = m_alloc(m, sizeof(c_t) * (n + 2));
    c[0] = c_mk(1, 0);
    for (int k = 0; k < n; k++) {
        c_t z = el(raices, k);
        for (int i = k + 1; i >= 1; i--) { c_t t = c_mul(c[i - 1], z); c[i] = c_mk(c[i].r - t.r, c[i].i - t.i); }
    }
    int cplx = 0;
    double mx = 0;
    for (int i = 0; i <= n; i++) if (fabs(c[i].r) > mx) mx = fabs(c[i].r);
    for (int i = 0; i <= n; i++) if (fabs(c[i].i) > 1e-10 * (mx > 1 ? mx : 1)) cplx = 1;
    valor_t *p = v_mat(m, 1, n + 1, cplx);
    for (int i = 0; i <= n; i++) { p->re[i] = c[i].r; if (cplx) p->im[i] = c[i].i; }
    RET(p);
}
BI(polyval)
{
    NOUSO;
    valor_t *p = num_arg(m, a[0], "polyval"), *x = num_arg(m, a[1], "polyval");
    v_exigir_real(m, p, "polyval");
    valor_t *r = v_mat(m, x->f, x->c, x->im != NULL);
    for (int k = 0; k < N_(x); k++) {
        c_t acc = c_mk(0, 0), z = el(x, k);
        for (int i = 0; i < N_(p); i++) { acc = c_mul(acc, z); acc.r += p->re[i]; }
        r->re[k] = acc.r; if (r->im) r->im[k] = acc.i;
    }
    v_simplificar(r);
    RET(r);
}
BI(polyder)
{
    NOUSO;
    valor_t *p = num_arg(m, a[0], "polyder");
    v_exigir_real(m, p, "polyder");
    int n = N_(p);
    if (n < 2) RET(v_real(m, 0));
    valor_t *r = v_mat(m, 1, n - 1, 0);
    for (int i = 0; i < n - 1; i++) r->re[i] = p->re[i] * (n - 1 - i);
    RET(r);
}
BI(polyint)
{
    NOUSO;
    valor_t *p = num_arg(m, a[0], "polyint");
    v_exigir_real(m, p, "polyint");
    int n = N_(p);
    valor_t *r = v_mat(m, 1, n + 1, 0);
    for (int i = 0; i < n; i++) r->re[i] = p->re[i] / (n - i);
    r->re[n] = na > 1 ? v_escalar(m, a[1], "polyint") : 0;
    RET(r);
}
BI(conv)
{
    NOUSO;
    valor_t *p = num_arg(m, a[0], "conv"), *q = num_arg(m, a[1], "conv");
    v_exigir_real(m, p, "conv"); v_exigir_real(m, q, "conv");
    int n = N_(p), k = N_(q);
    if (n == 0 || k == 0) RET(v_vacio(m));
    valor_t *r = v_mat(m, 1, n + k - 1, 0);
    for (int i = 0; i < n; i++) for (int j = 0; j < k; j++) r->re[i + j] += p->re[i] * q->re[j];
    RET(r);
}
BI(polyfit)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "polyfit"), *y = num_arg(m, a[1], "polyfit");
    v_exigir_real(m, x, "polyfit"); v_exigir_real(m, y, "polyfit");
    int n = N_(x), g = v_entero(m, a[2], "polyfit");
    if (N_(y) != n) m_error(m, "polyfit: x e y deben tener la misma longitud (%d y %d)", n, N_(y));
    if (g < 0 || g >= n) m_error(m, "polyfit: el grado debe estar entre 0 y %d (hay %d puntos)", n - 1, n);
    valor_t *p = v_mat(m, 1, g + 1, 0);
    if (num_polyfit(x->re, y->re, n, g, p->re) != NUM_OK) m_error(m, "polyfit: el ajuste no converge");
    out[0] = p;
    if (nout >= 2) {      /* coeficiente de determinación R^2 */
        double my = 0, sst = 0, sse = 0;
        for (int i = 0; i < n; i++) my += y->re[i];
        my /= n;
        for (int i = 0; i < n; i++) { double e = y->re[i] - num_polyval(p->re, g + 1, x->re[i]); sse += e * e; sst += (y->re[i] - my) * (y->re[i] - my); }
        out[1] = v_real(m, sst == 0 ? 1 : 1 - sse / sst);
        return 2;
    }
    return 1;
}
BI(reglin)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "reglin"), *y = num_arg(m, a[1], "reglin");
    v_exigir_real(m, x, "reglin"); v_exigir_real(m, y, "reglin");
    int n = N_(x);
    if (N_(y) != n || n < 2) m_error(m, "reglin: x e y deben tener la misma longitud (al menos 2)");
    double c[2];
    if (num_polyfit(x->re, y->re, n, 1, c) != NUM_OK) m_error(m, "reglin: el ajuste no converge");
    out[0] = v_real(m, c[0]); out[1] = v_real(m, c[1]);
    int k = 2;
    if (nout >= 3) {
        double my = 0, sst = 0, sse = 0;
        for (int i = 0; i < n; i++) my += y->re[i];
        my /= n;
        for (int i = 0; i < n; i++) { double e = y->re[i] - (c[0] * x->re[i] + c[1]); sse += e * e; sst += (y->re[i] - my) * (y->re[i] - my); }
        out[2] = v_real(m, sst == 0 ? 1 : 1 - sse / sst);
        k = 3;
    }
    return k;
}
BI(interp1)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "interp1"), *y = num_arg(m, a[1], "interp1"), *xi = num_arg(m, a[2], "interp1");
    v_exigir_real(m, x, "interp1"); v_exigir_real(m, y, "interp1");
    int n = N_(x);
    const char *met = na > 3 ? v_texto(m, a[3], "interp1") : "linear";
    if (N_(y) != n || n < 2) m_error(m, "interp1: x e y deben tener la misma longitud (al menos 2)");
    for (int i = 1; i < n; i++) if (x->re[i] <= x->re[i - 1]) m_error(m, "interp1: x debe ser estrictamente creciente");
    double *y2 = NULL;
    if (!strcmp(met, "spline")) { y2 = m_alloc(m, sizeof(double) * n); num_spline_natural(x->re, y->re, n, y2); }
    else if (strcmp(met, "linear") && strcmp(met, "nearest")) m_error(m, "interp1: método «%s» desconocido (linear, spline, nearest)", met);
    valor_t *r = v_mat(m, xi->f, xi->c, 0);
    for (int k = 0; k < N_(xi); k++) {
        double t = xi->re[k];
        if (t < x->re[0] || t > x->re[n - 1]) { r->re[k] = NAN; continue; }
        int lo = 0, hi = n - 1;
        while (hi - lo > 1) { int mid = (hi + lo) / 2; if (x->re[mid] > t) hi = mid; else lo = mid; }
        if (y2) r->re[k] = num_spline_eval(x->re, y->re, y2, n, t);
        else if (!strcmp(met, "nearest")) r->re[k] = (t - x->re[lo] < x->re[hi] - t) ? y->re[lo] : y->re[hi];
        else r->re[k] = y->re[lo] + (y->re[hi] - y->re[lo]) * (t - x->re[lo]) / (x->re[hi] - x->re[lo]);
    }
    RET(r);
}

/* ======================================================================= (6) resolución numérica */

typedef struct { motor_t *m; llam_t *c; } ctx_f_t;
static double cb_f1(void *ctx, double x) { ctx_f_t *z = ctx; return llam_real(z->m, z->c, x); }
typedef struct { motor_t *m; llam_t *c; int n; } ctx_s_t;
static void cb_sis(void *ctx, double t, const double *x, double *fx) { ctx_s_t *z = ctx; (void)t; llam_vec_x(z->m, z->c, x, z->n, fx); }
static void cb_edo(void *ctx, double t, const double *y, double *dy) { ctx_s_t *z = ctx; llam_vec(z->m, z->c, t, y, z->n, dy); }

BI(fsolve)
{
    NOUSO;
    /* fsolve(x0, f [, tol]) como en Scilab: [x, fval, info] */
    valor_t *x0 = num_arg(m, a[0], "fsolve");
    v_exigir_real(m, x0, "fsolve");
    double tol = na > 2 ? v_escalar(m, a[2], "fsolve") : 1e-12;
    int n = N_(x0);
    if (n < 1) m_error(m, "fsolve: falta el valor inicial");
    int info = 1;
    valor_t *x;
    double fval[1] = { 0 };
    valor_t *fv = NULL;
    if (n == 1) {
        llam_t *c = llam_preparar(m, a[1], 1);
        ctx_f_t z = { m, c };
        double raiz;
        if (num_buscar_raiz(cb_f1, &z, x0->re[0], tol, &raiz) != NUM_OK) {
            if (nout >= 3) { info = 4; raiz = x0->re[0]; }
            else m_error(m, "fsolve: no se encontró una solución cerca de %g con %s (prueba otro valor inicial o usa fzero(f, [a b]) con un intervalo que cambie de signo)", x0->re[0], llam_texto(c));
        }
        x = v_real(m, raiz);
        fval[0] = nout >= 2 ? cb_f1(&z, raiz) : 0;
        fv = v_real(m, fval[0]);
    } else {
        llam_t *c = llam_preparar(m, a[1], 1);
        ctx_s_t z = { m, c, n };
        x = v_copia(m, x0);
        if (num_sistema(cb_sis, &z, n, x->re, tol > 1e-10 ? tol : 1e-10) != NUM_OK) {
            if (nout >= 3) info = 4;
            else m_error(m, "fsolve: el sistema no converge desde ese punto inicial (el método de Newton necesita un valor inicial más cercano)");
        }
        fv = v_mat(m, n, 1, 0);
        if (nout >= 2) cb_sis(&z, 0, x->re, fv->re);
    }
    out[0] = x; out[1] = fv; out[2] = v_real(m, info);
    return nout >= 3 ? 3 : nout >= 2 ? 2 : 1;
}
BI(fzero)
{
    NOUSO;
    valor_t *r = num_arg(m, a[1], "fzero");
    v_exigir_real(m, r, "fzero");
    llam_t *c = llam_preparar(m, a[0], 1);
    ctx_f_t z = { m, c };
    double raiz;
    if (N_(r) >= 2) {
        double lo = r->re[0], hi = r->re[1];
        double fl = cb_f1(&z, lo), fh = cb_f1(&z, hi);
        if ((fl > 0) == (fh > 0) && fl != 0 && fh != 0) m_error(m, "fzero: f(%g) = %g y f(%g) = %g tienen el mismo signo: no hay seguridad de una raíz en [%g, %g]", lo, fl, hi, fh, lo, hi);
        if (num_brent_raiz(cb_f1, &z, lo, hi, 1e-14, &raiz) != NUM_OK) m_error(m, "fzero: no converge en el intervalo dado");
    } else if (num_buscar_raiz(cb_f1, &z, r->re[0], 1e-13, &raiz) != NUM_OK) m_error(m, "fzero: no se encontró una raíz cerca de %g", r->re[0]);
    out[0] = v_real(m, raiz);
    if (nout >= 2) { out[1] = v_real(m, cb_f1(&z, raiz)); return 2; }
    return 1;
}
typedef struct { ctx_f_t z; int neg; } ctx_neg_t;
static double cb_neg(void *cx, double t) { ctx_neg_t *p = cx; double f = cb_f1(&p->z, t); return p->neg ? -f : f; }
static int minimo(motor_t *m, int na, valor_t **a, int nout, valor_t **out, int maximo)
{
    const char *q = maximo ? "fmaxbnd" : "fminbnd";
    (void)na;
    llam_t *c = llam_preparar(m, a[0], 1);
    ctx_f_t z = { m, c };
    double lo = v_escalar(m, a[1], q), hi = v_escalar(m, a[2], q), x;
    if (!(lo < hi)) m_error(m, "%s: el intervalo [%g, %g] no es válido (a debe ser menor que b)", q, lo, hi);
    /* búsqueda previa en rejilla para no quedarse en un mínimo local lejano */
    int N = 200;
    double mejor = lo, fm = 0;
    for (int i = 0; i <= N; i++) {
        double t = lo + (hi - lo) * i / N, f = cb_f1(&z, t);
        if (maximo) f = -f;
        if (i == 0 || f < fm) { fm = f; mejor = t; }
    }
    double a0 = mejor - (hi - lo) / N, b0 = mejor + (hi - lo) / N;
    if (a0 < lo) a0 = lo;
    if (b0 > hi) b0 = hi;
    ctx_neg_t w = { z, maximo };
    if (num_brent_minimo(cb_neg, &w, a0, b0, 1e-12, &x) != NUM_OK) m_error(m, "%s: no converge", q);
    double fx = cb_f1(&z, x);
    /* los extremos del intervalo también son candidatos */
    double fa = cb_f1(&z, lo), fb = cb_f1(&z, hi);
    if (maximo ? fa > fx : fa < fx) { x = lo; fx = fa; }
    if (maximo ? fb > fx : fb < fx) { x = hi; fx = fb; }
    out[0] = v_real(m, x);
    if (nout >= 2) { out[1] = v_real(m, fx); return 2; }
    return 1;
}
BI(fminbnd) { return minimo(m, na, a, nout, out, 0); }
BI(fmaxbnd) { return minimo(m, na, a, nout, out, 1); }

BI(extremos)
{
    NOUSO;
    /* extremos locales de f en [a, b]: matriz de filas [x, f(x), tipo] con tipo -1 = mínimo, +1 = máximo */
    llam_t *c = llam_preparar(m, a[0], 1);
    ctx_f_t z = { m, c };
    double lo = v_escalar(m, a[1], "extremos"), hi = v_escalar(m, a[2], "extremos");
    int N = na > 3 ? v_entero(m, a[3], "extremos") : 600;
    if (!(lo < hi) || N < 4 || N > 20000) m_error(m, "extremos: intervalo o número de puntos no válido");
    double *ys = m_alloc(m, sizeof(double) * (N + 1));
    for (int i = 0; i <= N; i++) ys[i] = cb_f1(&z, lo + (hi - lo) * i / N);
    double res[64 * 3];
    int cnt = 0;
    for (int i = 1; i < N && cnt < 64; i++) {
        int es_max = ys[i] > ys[i - 1] && ys[i] >= ys[i + 1], es_min = ys[i] < ys[i - 1] && ys[i] <= ys[i + 1];
        if (!es_max && !es_min) continue;
        double a0 = lo + (hi - lo) * (i - 1) / N, b0 = lo + (hi - lo) * (i + 1) / N, x;
        ctx_neg_t w = { z, es_max };
        if (num_brent_minimo(cb_neg, &w, a0, b0, 1e-12, &x) != NUM_OK) continue;
        res[cnt * 3] = x; res[cnt * 3 + 1] = cb_f1(&z, x); res[cnt * 3 + 2] = es_max ? 1 : -1;
        cnt++;
    }
    valor_t *r = v_mat(m, cnt, 3, 0);
    for (int i = 0; i < cnt; i++) for (int j = 0; j < 3; j++) r->re[i + j * cnt] = res[i * 3 + j];
    RET(r);
}
BI(derivative)
{
    NOUSO;
    llam_t *c = llam_preparar(m, a[0], 1);
    ctx_f_t z = { m, c };
    valor_t *x = num_arg(m, a[1], "derivative");
    v_exigir_real(m, x, "derivative");
    int orden = na > 2 ? v_entero(m, a[2], "derivative") : 1;
    if (orden < 1 || orden > 2) m_error(m, "derivative: el orden debe ser 1 o 2");
    valor_t *r = v_mat(m, x->f, x->c, 0);
    for (int k = 0; k < N_(x); k++) r->re[k] = num_derivada(cb_f1, &z, x->re[k], orden);
    RET(r);
}
static int integrar(motor_t *m, llam_t *c, double lo, double hi, double tol, valor_t **out, int nout)
{
    ctx_f_t z = { m, c };
    double res, err;
    int r = num_integral(cb_f1, &z, lo, hi, tol, &res, &err);
    if (r == NUM_NO_CONVERGE) {
        if (!(err <= 1e-6 * (fabs(res) + 1e-3))) m_error(m, "integral: no converge (error estimado %g); la función puede tener una singularidad en [%g, %g]", err, lo, hi);
    } else if (r != NUM_OK) m_error(m, "integral: argumentos no válidos");
    if (res != res) m_error(m, "integral: el resultado no es un número (la función da NaN en el intervalo)");
    out[0] = v_real(m, res);
    if (nout >= 2) { out[1] = v_real(m, err); return 2; }
    return 1;
}
BI(intg) { NOUSO; /* intg(a, b, f [, tol]) */ return integrar(m, llam_preparar(m, a[2], 1), v_escalar(m, a[0], "intg"), v_escalar(m, a[1], "intg"), na > 3 ? v_escalar(m, a[3], "intg") : 1e-10, out, nout); }
BI(integral) { NOUSO; /* integral(f, a, b [, tol]) */ return integrar(m, llam_preparar(m, a[0], 1), v_escalar(m, a[1], "integral"), v_escalar(m, a[2], "integral"), na > 3 ? v_escalar(m, a[3], "integral") : 1e-10, out, nout); }
BI(integrate)
{
    NOUSO;
    /* integrate("expr", "x", a, b): como en Scilab */
    llam_t *c = llam_preparar(m, a[0], 1);
    const char *v = v_texto(m, a[1], "integrate");
    if (c->tipo == 2) snprintf(c->var1, sizeof c->var1, "%.7s", v);
    return integrar(m, c, v_escalar(m, a[2], "integrate"), v_escalar(m, a[3], "integrate"), 1e-10, out, nout);
}
BI(ode)
{
    NOUSO;
    int k = 0;
    if (a[0]->tipo == V_STR && na >= 5) k = 1;                /* ode("rk", y0, t0, t, f): se ignora el método */
    if (na - k < 4) m_error(m, "ode: ode(y0, t0, t, f) o ode(y0, t0, t, rtol, atol, f)");
    valor_t *y0 = num_arg(m, a[k], "ode"), *t0 = a[k + 1], *t = num_arg(m, a[k + 2], "ode");
    double rtol = 1e-10, atol = 1e-12;
    valor_t *f = a[na - 1];
    if (na - k >= 6) { rtol = v_escalar(m, a[k + 3], "ode"); atol = v_escalar(m, a[k + 4], "ode"); }
    v_exigir_real(m, y0, "ode"); v_exigir_real(m, t, "ode");
    int n = N_(y0), nt = N_(t);
    if (n < 1 || nt < 1) m_error(m, "ode: faltan datos iniciales o tiempos");
    double ini = v_escalar(m, t0, "ode");
    for (int i = 1; i < nt; i++) if ((t->re[i] - t->re[i - 1]) * (t->re[nt - 1] - ini) < 0) m_error(m, "ode: los tiempos deben ir ordenados en un solo sentido");
    llam_t *c = llam_preparar(m, f, 2);
    ctx_s_t z = { m, c, n };
    double *sal = m_alloc(m, sizeof(double) * (n * nt + 1));
    int r = num_ode45(cb_edo, &z, n, y0->re, ini, t->re, nt, rtol, atol, sal);
    if (r == NUM_NO_CONVERGE) m_error(m, "ode: el paso se vuelve demasiado pequeño (¿la solución explota o el problema es rígido?)");
    if (r != NUM_OK) m_error(m, "ode: argumentos no válidos");
    RET(v_desde_filas(m, sal, n, nt));
}
BI(deff)
{
    NOUSO;
    const char *proto = v_texto(m, a[0], "deff"), *codigo = v_texto(m, a[1], "deff");
    /* salida: lo que hay antes del '=' del prototipo */
    char salida[64] = "";
    const char *eq = strchr(proto, '=');
    if (eq) {
        size_t l = (size_t)(eq - proto);
        if (l >= sizeof salida) m_error(m, "deff: prototipo demasiado largo");
        memcpy(salida, proto, l); salida[l] = 0;
        char *q = salida;
        while (*q == ' ' || *q == '[') q++;
        memmove(salida, q, strlen(q) + 1);
        size_t e = strlen(salida);
        while (e > 0 && (salida[e - 1] == ' ' || salida[e - 1] == ']')) salida[--e] = 0;
        char *coma = strchr(salida, ',');
        if (coma) *coma = 0;
    }
    int asigna = 0;
    if (salida[0]) {
        const char *p = codigo;
        size_t ls = strlen(salida);
        while ((p = strstr(p, salida)) != NULL) {
            const char *q = p + ls;
            while (*q == ' ') q++;
            if ((p == codigo || !(isalnum((unsigned char)p[-1]) || p[-1] == '_')) && *q == '=' && q[1] != '=') { asigna = 1; break; }
            p += ls;
        }
    }
    size_t tam = strlen(proto) + strlen(codigo) + 96;
    char *src = malloc(tam);
    if (!src) m_error(m, "memoria insuficiente");
    if (!salida[0] || asigna) snprintf(src, tam, "function %s\n%s;\nendfunction\n", proto, codigo);
    else snprintf(src, tam, "function %s\n%s = %s;\nendfunction\n", proto, salida, codigo);
    int r = 0;
    char err[256] = "";
    jmp_buf viejo;
    memcpy(&viejo, &m->salto, sizeof viejo);
    if (setjmp(m->salto)) { snprintf(err, sizeof err, "%s", m->err); r = -1; }
    else ejecutar_texto_interno(m, src);
    memcpy(&m->salto, &viejo, sizeof viejo);
    free(src);
    if (r < 0) m_error(m, "deff: %s", err);
    return 0;
}

/* ======================================================================= (7) texto, formato y sistema */

static void emitir_valor_sin_nombre(motor_t *m, valor_t *v)
{
    char *s = NULL;
    size_t tam = 0, cap = 0;
    formatear_valor(m, v, "_", &s, &tam, &cap);
    if (!s) return;
    char *p = s;
    if (!strncmp(p, "_ = [", 5)) p += 4;
    else if (!strncmp(p, "_ =\n\n", 5)) p += 5;
    else if (!strncmp(p, "_ = ", 4)) p += 4;
    if (m->emitir) m->emitir(m->emitir_ctx, p);
    free(s);
}
BI(disp)
{
    NOUSO;
    for (int i = 0; i < na; i++) {
        if (a[i]->tipo == V_STR) { m_emitir(m, "%s\n", a[i]->txt); continue; }
        emitir_valor_sin_nombre(m, a[i]);
    }
    return 0;
}

/* formato tipo printf: cada elemento de los argumentos se consume por turno y se repite el formato mientras sobren */
static char *formatear_printf(motor_t *m, int na, valor_t **a, const char *q)
{
    const char *fmt = v_texto(m, a[0], q);
    int total = 0;
    for (int i = 1; i < na; i++) total += a[i]->tipo == V_STR ? 1 : N_(a[i]);
    typedef struct { int txt; double d; const char *s; } it_t;
    it_t *items = m_alloc(m, sizeof(it_t) * (total + 1));
    int k = 0;
    for (int i = 1; i < na; i++) {
        if (a[i]->tipo == V_STR) { items[k].txt = 1; items[k].s = a[i]->txt; k++; }
        else for (int j = 0; j < N_(a[i]); j++) { items[k].d = a[i]->re[j]; k++; }
    }
    size_t cap = 256, len = 0;
    char *sal = malloc(cap);
    if (!sal) m_error(m, "memoria insuficiente");
    int pos = 0, vueltas = 0;
    do {
        const char *p = fmt;
        int consumio = 0;
        while (*p) {
            char tmp[400];
            if (*p == '\\' && p[1]) {
                char c = p[1] == 'n' ? '\n' : p[1] == 't' ? '\t' : p[1] == '\\' ? '\\' : p[1] == 'r' ? '\r' : 0;
                if (c) { tmp[0] = c; tmp[1] = 0; p += 2; }
                else { tmp[0] = *p++; tmp[1] = 0; }
            } else if (*p == '%' && p[1] == '%') { tmp[0] = '%'; tmp[1] = 0; p += 2; }
            else if (*p == '%') {
                char spec[24];
                int l = 0;
                spec[l++] = *p++;
                while (*p && strchr("-+ #0123456789.", *p) && l < 18) spec[l++] = *p++;
                char tipo = *p ? *p++ : 'd';
                if (pos >= total && total > 0 && vueltas > 0) { break; }
                it_t it = pos < total ? items[pos] : (it_t){ 0, 0, NULL };
                if (pos < total) { pos++; consumio = 1; }
                if (tipo == 'd' || tipo == 'i' || tipo == 'u') {
                    if (it.txt) { spec[l++] = 's'; spec[l] = 0; snprintf(tmp, sizeof tmp, spec, it.s); }
                    else if (it.d == floor(it.d) && fabs(it.d) < 1e15) {
                        spec[l] = 0;
                        char *dot = strchr(spec, '.');
                        if (dot) { *dot = 0; l = (int)(dot - spec); }
                        spec[l++] = '.'; spec[l++] = '0'; spec[l++] = 'f'; spec[l] = 0;
                        snprintf(tmp, sizeof tmp, spec, it.d);
                    } else { spec[l++] = 'g'; spec[l] = 0; snprintf(tmp, sizeof tmp, spec, it.d); }
                } else if (tipo == 'f' || tipo == 'e' || tipo == 'g' || tipo == 'E' || tipo == 'G') {
                    spec[l++] = tipo; spec[l] = 0;
                    snprintf(tmp, sizeof tmp, spec, it.txt ? 0.0 : it.d);
                } else if (tipo == 's') {
                    spec[l++] = 's'; spec[l] = 0;
                    if (it.txt) snprintf(tmp, sizeof tmp, spec, it.s);
                    else { char nb[64]; formato_num(m, it.d, nb, sizeof nb); snprintf(tmp, sizeof tmp, spec, nb); }
                } else if (tipo == 'c') { tmp[0] = it.txt ? it.s[0] : (char)it.d; tmp[1] = 0; }
                else if (tipo == 'x' || tipo == 'X' || tipo == 'o') { spec[l++] = 'l'; spec[l++] = tipo; spec[l] = 0; snprintf(tmp, sizeof tmp, spec, (unsigned long)it.d); }
                else { snprintf(tmp, sizeof tmp, "%%%c", tipo); }
            } else { tmp[0] = *p++; tmp[1] = 0; }
            size_t tl = strlen(tmp);
            if (len + tl + 1 > cap) { cap = (len + tl + 1) * 2; sal = realloc(sal, cap); if (!sal) m_error(m, "memoria insuficiente"); }
            memcpy(sal + len, tmp, tl + 1); len += tl;
        }
        vueltas++;
        if (!consumio) break;
    } while (pos < total && vueltas < 100000);
    sal[len] = 0;
    return sal;
}
BI(printf) { NOUSO; char *s = formatear_printf(m, na, a, "printf"); if (m->emitir) m->emitir(m->emitir_ctx, s); free(s); return 0; }
BI(sprintf) { NOUSO; char *s = formatear_printf(m, na, a, "sprintf"); valor_t *r = v_str(m, s); free(s); RET(r); }
BI(string)
{
    NOUSO;
    valor_t *x = a[0];
    if (x->tipo != V_MAT) RET(x);
    char *s = NULL;
    size_t tam = 0, cap = 0;
    for (int k = 0; k < N_(x); k++) {
        char t[80];
        if (x->es_bool) snprintf(t, sizeof t, "%s", x->re[k] != 0 ? "T" : "F");
        else if (x->im) formato_cplx(m, x->re[k], x->im[k], t, sizeof t); else formato_num(m, x->re[k], t, sizeof t);
        if (k) sal_agregar(&s, &tam, &cap, " ");
        sal_agregar(&s, &tam, &cap, t);
    }
    valor_t *r = v_str(m, s ? s : "");
    free(s);
    RET(r);
}
BI(rat)
{
    NOUSO;
    double x = v_escalar(m, a[0], "rat");
    long p, q;
    char b[64];
    if (num_fraccion(x, 1000000, 1e-12, &p, &q)) { if (q == 1) snprintf(b, sizeof b, "%ld", p); else snprintf(b, sizeof b, "%ld/%ld", p, q); }
    else formato_num(m, x, b, sizeof b);
    RET(v_str(m, b));
}
BI(upper) { NOUSO; valor_t *r = v_copia(m, a[0]); if (r->tipo != V_MAT) for (char *p = r->txt; *p; p++) *p = (char)toupper((unsigned char)*p); RET(r); }
BI(lower) { NOUSO; valor_t *r = v_copia(m, a[0]); if (r->tipo != V_MAT) for (char *p = r->txt; *p; p++) *p = (char)tolower((unsigned char)*p); RET(r); }
BI(part)
{
    NOUSO;
    const char *s = v_texto(m, a[0], "part");
    valor_t *ix = num_arg(m, a[1], "part");
    size_t l = strlen(s);
    char *b = m_alloc(m, N_(ix) + 1);
    for (int k = 0; k < N_(ix); k++) { int i = (int)ix->re[k]; if (i < 1 || (size_t)i > l) m_error(m, "part: posición %d fuera del texto (longitud %d)", i, (int)l); b[k] = s[i - 1]; }
    RET(v_str(m, b));
}
BI(strrep)
{
    NOUSO;
    const char *s = v_texto(m, a[0], "strrep"), *de = v_texto(m, a[1], "strrep"), *por = v_texto(m, a[2], "strrep");
    size_t ld = strlen(de);
    if (ld == 0) RET(a[0]);
    char *b = m_alloc(m, strlen(s) * (strlen(por) + 1) + 2);
    char *w = b;
    while (*s) { if (!strncmp(s, de, ld)) { strcpy(w, por); w += strlen(por); s += ld; } else *w++ = *s++; }
    RET(v_str(m, b));
}
BI(strcat) { NOUSO; size_t t = 1; for (int i = 0; i < na; i++) t += strlen(v_texto(m, a[i], "strcat")); char *b = m_alloc(m, t); for (int i = 0; i < na; i++) strcat(b, a[i]->txt); RET(v_str(m, b)); }
BI(evstr)
{
    NOUSO;
    const char *s = v_texto(m, a[0], "evstr");
    analiz_t p;
    nodo_t *b = analizar_texto(&p, m, s);
    if (b->n != 1 || b->l[0]->tipo != S_EXPR) m_error(m, "evstr: se esperaba una expresión");
    RET(v_copia(m, eval(m, b->l[0]->a)));
}
BI(execstr) { NOUSO; ejecutar_texto_interno(m, v_texto(m, a[0], "execstr")); return 0; }
BI(exec)
{
    NOUSO;
    const char *ruta = v_texto(m, a[0], "exec");
    FILE *f = fopen(ruta, "rb");
    if (!f) m_error(m, "exec: no se puede abrir «%s»", ruta);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > 8 * 1024 * 1024) { fclose(f); m_error(m, "exec: «%s» es demasiado grande", ruta); }
    char *t = malloc((size_t)n + 1);
    if (!t) { fclose(f); m_error(m, "memoria insuficiente"); }
    size_t k = fread(t, 1, (size_t)n, f);
    t[k] = 0;
    fclose(f);
    char err[256] = "";
    jmp_buf viejo;
    int r = 0;
    memcpy(&viejo, &m->salto, sizeof viejo);
    if (setjmp(m->salto)) { snprintf(err, sizeof err, "%s", m->err); r = -1; }
    else ejecutar_texto_interno(m, t);
    memcpy(&m->salto, &viejo, sizeof viejo);
    free(t);
    if (r < 0) m_error(m, "%s: %s", ruta, err);
    return 0;
}
BI(error) { NOUSO; m_error(m, "%s", v_texto(m, a[0], "error")); }
BI(warning) { NOUSO; m_emitir(m, "aviso: %s\n", v_texto(m, a[0], "warning")); return 0; }
BI(clear)
{
    NOUSO;
    if (na == 0) { amb_vaciar(amb_actual(m)); return 0; }
    for (int i = 0; i < na; i++) var_quitar(m, v_texto(m, a[i], "clear"));
    return 0;
}
BI(clc) { NOUSO; return 0; }
BI(who)
{
    NOUSO;
    ambito_t *s = amb_actual(m);
    if (s->n == 0) m_emitir(m, "(no hay variables definidas)\n");
    for (int i = 0; i < s->n; i++) {
        char b[160];
        motor_resumen_variable(m, i, b, sizeof b);
        if (m->nambitos == 1) m_emitir(m, "%s\n", b); else m_emitir(m, "%s\n", s->vars[i].nombre);
    }
    return 0;
}
BI(exists) { NOUSO; const char *n = v_texto(m, a[0], "exists"); RET(v_bool(m, var_buscar(m, n) != NULL)); }
BI(isdef) { NOUSO; const char *n = v_texto(m, a[0], "isdef"); RET(v_bool(m, var_buscar(m, n) != NULL || funcion_existe(m, n))); }
BI(quit) { NOUSO; m->salir = 1; return 0; }
BI(nargin) { NOUSO; RET(v_real(m, amb_actual(m)->nargin)); }
BI(nargout) { NOUSO; RET(v_real(m, amb_actual(m)->nargout)); }
BI(format)
{
    NOUSO;
    if (na == 0) { m_emitir(m, "format: %d cifras%s\n", m->digitos, m->modo_frac ? ", fracciones" : ""); return 0; }
    if (a[0]->tipo == V_STR) {
        const char *t = a[0]->txt;
        if (!strcmp(t, "frac") || !strcmp(t, "fraccion")) { m->modo_frac = 1; return 0; }
        if (!strcmp(t, "decimal") || !strcmp(t, "short")) { m->modo_frac = 0; if (!strcmp(t, "short")) m->digitos = 6; return 0; }
        if (!strcmp(t, "long")) { m->modo_frac = 0; m->digitos = 16; return 0; }
        if (!strcmp(t, "v") && na > 1) { m->digitos = v_entero(m, a[1], "format"); return 0; }
        m_error(m, "format: opciones: \"frac\", \"decimal\", \"short\", \"long\" o un número de cifras");
    }
    int d = v_entero(m, a[0], "format");
    if (d < 2 || d > 17) m_error(m, "format: el número de cifras debe estar entre 2 y 17");
    m->digitos = d;
    m->modo_frac = 0;
    return 0;
}
static double ahora(void)
{
    struct timespec ts;
    clock_gettime(1, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static double t_inicio;
BI(tic) { NOUSO; t_inicio = ahora(); return 0; }
BI(toc) { NOUSO; RET(v_real(m, ahora() - t_inicio)); }
BI(help)
{
    NOUSO;
    if (na == 0) {
        m_emitir(m, "Coruja: calculadora avanzada. Escribe help nombre para ver una función, por ejemplo help fsolve.\n"
                    "Grupos: matemáticas (sin, exp, sqrt...), matrices (zeros, eye, inv, det, spec...), estadística (mean, stdev...),\n"
                    "polinomios (roots, poly, polyfit...), resolver (fsolve, fzero, intg, derivative, ode, fminbnd, extremos),\n"
                    "gráficos (plot, fplot, clf, xtitle), unidades (convertir, constante). Funciones disponibles: %d.\n"
                    "Manual completo con ejemplos: ayuda coruja (en la ventana, el botón Ayuda o F1).\n", motor_n_builtins);
        return 0;
    }
    const char *n = v_texto(m, a[0], "help");
    const char *h = motor_ayuda(n);
    if (!h) {
        m_emitir(m, "no hay ayuda para «%s»", n);
        const char *cand[8];
        int c = motor_completar(m, n, cand, 8);
        if (c) { m_emitir(m, "; ¿quizás: "); for (int i = 0; i < c; i++) m_emitir(m, "%s%s", i ? ", " : "", cand[i]); m_emitir(m, "?"); }
        m_emitir(m, "\n");
        return 0;
    }
    m_emitir(m, "%s\n(manual: ayuda coruja-funciones)\n", h);
    return 0;
}
BI(apropos)
{
    NOUSO;
    const char *q = v_texto(m, a[0], "apropos");
    int n = 0;
    for (int i = 0; i < motor_n_builtins; i++) if (strstr(motor_builtins[i].nombre, q) || strstr(motor_builtins[i].ayuda, q)) { m_emitir(m, "%s\n", motor_builtins[i].nombre); n++; }
    if (!n) m_emitir(m, "(nada)\n");
    return 0;
}

/* ======================================================================= (8) gráficos: solo guardan datos; la ventana o el exportador los dibujan */

static void traza_nueva(motor_t *m, const char *nombre, const double *x, const double *y, int n, const char *estilo, const char *funcion, double a, double b)
{
    figura_t *f = &m->fig;
    if (f->n >= TRAZA_MAX) m_error(m, "gráfico: demasiadas curvas (máximo %d); usa clf para empezar de nuevo", TRAZA_MAX);
    traza_t *t = &f->trazas[f->n];
    memset(t, 0, sizeof *t);
    snprintf(t->nombre, sizeof t->nombre, "%s", nombre);
    t->color = f->n % 12; t->linea = 1;
    if (estilo) {
        int linea_dada = 0;
        for (const char *p = estilo; *p; p++) {
            switch (*p) {
            case 'b': t->color = 0; break;
            case 'r': t->color = 3; break;
            case 'g': t->color = 2; break;
            case 'k': t->color = 10; break;
            case 'm': t->color = 4; break;
            case 'c': t->color = 9; break;
            case 'y': t->color = 8; break;
            case 'o': t->marca = 1; break;
            case 'x': case '+': t->marca = 2; break;
            case 's': case '*': t->marca = 3; break;
            case '-': if (p[1] == '-') { t->linea = 2; p++; } else t->linea = 1; linea_dada = 1; break;
            case ':': t->linea = 2; linea_dada = 1; break;
            default: break;
            }
        }
        if (t->marca && !linea_dada) t->linea = 0;
    }
    t->n = n;
    t->x = malloc(sizeof(double) * (n + 1)); t->y = malloc(sizeof(double) * (n + 1));
    if (!t->x || !t->y) { free(t->x); free(t->y); t->x = t->y = NULL; t->n = 0; m_error(m, "memoria insuficiente"); }
    memcpy(t->x, x, sizeof(double) * n); memcpy(t->y, y, sizeof(double) * n);
    if (funcion) { snprintf(t->funcion, sizeof t->funcion, "%s", funcion); t->a = a; t->b = b; }
    f->n++;
    fig_cambio(m);
}

BI(plot)
{
    NOUSO;
    int i = 0;
    while (i < na) {
        valor_t *x = NULL, *y;
        if (a[i]->tipo != V_MAT) m_error(m, "plot: se esperaban datos numéricos (x, y) y luego, opcionalmente, un estilo como \"r--\"");
        if (i + 1 < na && a[i + 1]->tipo == V_MAT) { x = a[i]; y = a[i + 1]; i += 2; }
        else { y = a[i]; i++; }
        const char *est = NULL;
        if (i < na && a[i]->tipo == V_STR) { est = a[i]->txt; i++; }
        v_exigir_real(m, y, "plot");
        if (x) v_exigir_real(m, x, "plot");
        int n = (y->f == 1 || y->c == 1) ? N_(y) : y->f;
        int ncur = (y->f == 1 || y->c == 1) ? 1 : y->c;
        double *xs = m_alloc(m, sizeof(double) * (n + 1));
        for (int k = 0; k < n; k++) xs[k] = x ? (x->f == 1 || x->c == 1 ? (k < N_(x) ? x->re[k] : 0) : x->re[k]) : k + 1;
        if (x && (x->f == 1 || x->c == 1) && N_(x) != n) m_error(m, "plot: x tiene %d valores e y tiene %d", N_(x), n);
        for (int c = 0; c < ncur; c++) {
            char nm[40];
            snprintf(nm, sizeof nm, "curva %d", m->fig.n + 1);
            traza_nueva(m, nm, xs, y->re + c * n, n, est, NULL, 0, 0);
        }
    }
    return 0;
}
BI(fplot)
{
    NOUSO;
    /* fplot(f, [a b] [, estilo]) y fplot2d(x, f) */
    valor_t *f, *rango;
    const char *est = NULL;
    if (a[0]->tipo == V_MAT) { rango = a[0]; f = a[1]; if (na > 2 && a[2]->tipo == V_STR) est = a[2]->txt; }
    else { f = a[0]; rango = a[1]; if (na > 2 && a[2]->tipo == V_STR) est = a[2]->txt; }
    if (rango->tipo != V_MAT || N_(rango) < 2) m_error(m, "fplot: se esperaba un intervalo [a b]");
    v_exigir_real(m, rango, "fplot");
    llam_t *c = llam_preparar(m, f, 1);
    ctx_f_t z = { m, c };
    int n;
    double *xs;
    double lo = rango->re[0], hi = rango->re[N_(rango) - 1];
    if (N_(rango) > 2) { n = N_(rango); xs = rango->re; lo = xs[0]; hi = xs[n - 1]; }
    else {
        if (!(lo < hi)) m_error(m, "fplot: el intervalo [%g, %g] no es válido", lo, hi);
        n = 400;
        xs = m_alloc(m, sizeof(double) * n);
        for (int i = 0; i < n; i++) xs[i] = lo + (hi - lo) * i / (n - 1);
    }
    double *ys = m_alloc(m, sizeof(double) * n);
    m->tolerante = 1;
    for (int i = 0; i < n; i++) ys[i] = cb_f1(&z, xs[i]);
    m->tolerante = 0;
    traza_nueva(m, llam_texto(c), xs, ys, n, est, N_(rango) > 2 ? NULL : llam_texto(c), lo, hi);
    return 0;
}
BI(clf)
{
    NOUSO;
    figura_t *f = &m->fig;
    for (int i = 0; i < f->n; i++) { free(f->trazas[i].x); free(f->trazas[i].y); }
    memset(f, 0, sizeof *f);
    f->rejilla = 1; f->leyenda = 1;
    fig_cambio(m);
    return 0;
}
BI(xtitle)
{
    NOUSO;
    if (na > 0) snprintf(m->fig.titulo, sizeof m->fig.titulo, "%s", v_texto(m, a[0], "xtitle"));
    if (na > 1) snprintf(m->fig.etiqueta_x, sizeof m->fig.etiqueta_x, "%s", v_texto(m, a[1], "xtitle"));
    if (na > 2) snprintf(m->fig.etiqueta_y, sizeof m->fig.etiqueta_y, "%s", v_texto(m, a[2], "xtitle"));
    fig_cambio(m);
    return 0;
}
BI(xlabel) { NOUSO; snprintf(m->fig.etiqueta_x, sizeof m->fig.etiqueta_x, "%s", v_texto(m, a[0], "xlabel")); fig_cambio(m); return 0; }
BI(ylabel) { NOUSO; snprintf(m->fig.etiqueta_y, sizeof m->fig.etiqueta_y, "%s", v_texto(m, a[0], "ylabel")); fig_cambio(m); return 0; }
BI(title) { NOUSO; snprintf(m->fig.titulo, sizeof m->fig.titulo, "%s", v_texto(m, a[0], "title")); fig_cambio(m); return 0; }
BI(legend)
{
    NOUSO;
    for (int i = 0; i < na && i < m->fig.n; i++) snprintf(m->fig.trazas[i].nombre, sizeof m->fig.trazas[i].nombre, "%s", v_texto(m, a[i], "legend"));
    m->fig.leyenda = 1;
    fig_cambio(m);
    return 0;
}
BI(grid)
{
    NOUSO;
    if (na == 0) m->fig.rejilla = !m->fig.rejilla;
    else { const char *t = v_texto(m, a[0], "grid"); m->fig.rejilla = strcmp(t, "off") != 0; }
    fig_cambio(m);
    return 0;
}
BI(axis)
{
    NOUSO;
    if (a[0]->tipo == V_STR) { m->fig.limites_fijos = 0; fig_cambio(m); return 0; }
    valor_t *v = num_arg(m, a[0], "axis");
    if (N_(v) != 4) m_error(m, "axis: se esperaba [xmin xmax ymin ymax]");
    if (!(v->re[0] < v->re[1] && v->re[2] < v->re[3])) m_error(m, "axis: los límites deben ser mínimo < máximo");
    m->fig.limites_fijos = 1;
    m->fig.xmin = v->re[0]; m->fig.xmax = v->re[1]; m->fig.ymin = v->re[2]; m->fig.ymax = v->re[3];
    fig_cambio(m);
    return 0;
}
BI(marcar)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "marcar"), *y = num_arg(m, a[1], "marcar");
    v_exigir_real(m, x, "marcar"); v_exigir_real(m, y, "marcar");
    if (N_(x) != N_(y)) m_error(m, "marcar: x e y deben tener la misma longitud");
    for (int k = 0; k < N_(x) && m->fig.np < 64; k++) {
        punto_t *p = &m->fig.puntos[m->fig.np++];
        p->x = x->re[k]; p->y = y->re[k];
        p->color = 3;
        if (na > 2) snprintf(p->texto, sizeof p->texto, "%s", v_texto(m, a[2], "marcar"));
        else { char b[24]; formato_num(m, y->re[k], b, sizeof b); snprintf(p->texto, sizeof p->texto, "%s", b); }
    }
    fig_cambio(m);
    return 0;
}
BI(xs2png)
{
    NOUSO;
    const char *ruta = v_texto(m, a[na - 1], "xs2png");
    if (!m->exportar) m_error(m, "xs2png: este programa no puede exportar gráficos");
    if (m->fig.n == 0) m_error(m, "xs2png: no hay ningún gráfico que exportar (usa plot o fplot antes)");
    if (m->exportar(m->exportar_ctx, &m->fig, ruta) != 0) m_error(m, "xs2png: no se pudo escribir «%s»", ruta);
    m_emitir(m, "gráfico guardado en %s\n", ruta);
    return 0;
}
BI(nop) { NOUSO; return 0; }

/* ======================================================================= (9) unidades y constantes */

typedef struct { const char *n; double f; int cat; } unidad_t;
static const char *const CATS[] = { "longitud", "masa", "tiempo", "área", "volumen", "velocidad", "presión", "energía", "potencia", "ángulo", "fuerza", "temperatura" };
static const unidad_t UNIDADES[] = {
    { "m", 1, 0 }, { "km", 1000, 0 }, { "cm", 0.01, 0 }, { "mm", 0.001, 0 }, { "um", 1e-6, 0 }, { "nm", 1e-9, 0 }, { "in", 0.0254, 0 }, { "ft", 0.3048, 0 }, { "yd", 0.9144, 0 }, { "mi", 1609.344, 0 }, { "nmi", 1852, 0 },
    { "kg", 1, 1 }, { "g", 1e-3, 1 }, { "mg", 1e-6, 1 }, { "t", 1000, 1 }, { "lb", 0.45359237, 1 }, { "oz", 0.028349523125, 1 },
    { "s", 1, 2 }, { "ms", 1e-3, 2 }, { "us", 1e-6, 2 }, { "min", 60, 2 }, { "h", 3600, 2 }, { "d", 86400, 2 }, { "semana", 604800, 2 }, { "anio", 31557600, 2 },
    { "m2", 1, 3 }, { "cm2", 1e-4, 3 }, { "km2", 1e6, 3 }, { "ha", 1e4, 3 }, { "ft2", 0.09290304, 3 }, { "in2", 6.4516e-4, 3 }, { "acre", 4046.8564224, 3 }, { "mi2", 2589988.110336, 3 },
    { "m3", 1, 4 }, { "l", 1e-3, 4 }, { "ml", 1e-6, 4 }, { "cm3", 1e-6, 4 }, { "gal", 0.003785411784, 4 }, { "galuk", 0.00454609, 4 }, { "ft3", 0.028316846592, 4 }, { "in3", 1.6387064e-5, 4 }, { "floz", 2.95735295625e-5, 4 },
    { "m/s", 1, 5 }, { "km/h", 1.0 / 3.6, 5 }, { "mph", 0.44704, 5 }, { "kn", 1852.0 / 3600.0, 5 }, { "ft/s", 0.3048, 5 },
    { "Pa", 1, 6 }, { "kPa", 1e3, 6 }, { "MPa", 1e6, 6 }, { "bar", 1e5, 6 }, { "mbar", 100, 6 }, { "atm", 101325, 6 }, { "psi", 6894.757293168, 6 }, { "mmHg", 133.322387415, 6 }, { "torr", 133.322368421, 6 },
    { "J", 1, 7 }, { "kJ", 1e3, 7 }, { "MJ", 1e6, 7 }, { "cal", 4.184, 7 }, { "kcal", 4184, 7 }, { "Wh", 3600, 7 }, { "kWh", 3.6e6, 7 }, { "eV", 1.602176634e-19, 7 }, { "BTU", 1055.05585262, 7 },
    { "W", 1, 8 }, { "kW", 1e3, 8 }, { "MW", 1e6, 8 }, { "hp", 745.69987158227, 8 }, { "CV", 735.49875, 8 },
    { "rad", 1, 9 }, { "deg", 0.017453292519943295, 9 }, { "grad", 0.015707963267948967, 9 }, { "rev", 6.283185307179586, 9 },
    { "N", 1, 10 }, { "kN", 1e3, 10 }, { "lbf", 4.4482216152605, 10 }, { "kgf", 9.80665, 10 }, { "dyn", 1e-5, 10 },
    { "C", 1, 11 }, { "K", 1, 11 }, { "F", 1, 11 },
};
static const unidad_t *unidad_buscar(motor_t *m, const char *n)
{
    for (size_t i = 0; i < sizeof UNIDADES / sizeof UNIDADES[0]; i++) if (!strcmp(UNIDADES[i].n, n)) return &UNIDADES[i];
    m_error(m, "convertir: unidad desconocida «%s» (mira help convertir)", n);
}
BI(convertir)
{
    NOUSO;
    valor_t *x = num_arg(m, a[0], "convertir");
    v_exigir_real(m, x, "convertir");
    const unidad_t *de = unidad_buscar(m, v_texto(m, a[1], "convertir")), *aa = unidad_buscar(m, v_texto(m, a[2], "convertir"));
    if (de->cat != aa->cat) m_error(m, "convertir: no se puede pasar de %s (%s) a %s (%s)", de->n, CATS[de->cat], aa->n, CATS[aa->cat]);
    valor_t *r = v_mat(m, x->f, x->c, 0);
    for (int k = 0; k < N_(x); k++) {
        double v = x->re[k];
        if (de->cat == 11) {
            double K = de->n[0] == 'C' ? v + 273.15 : de->n[0] == 'F' ? (v - 32) * 5 / 9 + 273.15 : v;
            r->re[k] = aa->n[0] == 'C' ? K - 273.15 : aa->n[0] == 'F' ? (K - 273.15) * 9 / 5 + 32 : K;
        } else r->re[k] = v * de->f / aa->f;
    }
    RET(r);
}
static const struct { const char *n; double v; const char *d; } CONSTANTES[] = {
    { "c", 299792458, "velocidad de la luz (m/s)" }, { "g", 9.80665, "gravedad estándar (m/s^2)" }, { "G", 6.67430e-11, "constante gravitatoria (m^3/(kg s^2))" },
    { "h", 6.62607015e-34, "constante de Planck (J s)" }, { "hbar", 1.054571817e-34, "Planck reducida (J s)" }, { "kB", 1.380649e-23, "Boltzmann (J/K)" },
    { "NA", 6.02214076e23, "Avogadro (1/mol)" }, { "e", 1.602176634e-19, "carga elemental (C)" }, { "me", 9.1093837015e-31, "masa del electrón (kg)" },
    { "mp", 1.67262192369e-27, "masa del protón (kg)" }, { "mn", 1.67492749804e-27, "masa del neutrón (kg)" }, { "R", 8.314462618, "gases ideales (J/(mol K))" },
    { "sigma", 5.670374419e-8, "Stefan-Boltzmann (W/(m^2 K^4))" }, { "eps0", 8.8541878128e-12, "permitividad del vacío (F/m)" }, { "mu0", 1.25663706212e-6, "permeabilidad del vacío (N/A^2)" },
    { "atm", 101325, "atmósfera estándar (Pa)" }, { "F", 96485.33212, "Faraday (C/mol)" }, { "alpha", 7.2973525693e-3, "estructura fina" },
    { "u", 1.66053906660e-27, "unidad de masa atómica (kg)" }, { "au", 1.495978707e11, "unidad astronómica (m)" }, { "ly", 9.4607304725808e15, "año luz (m)" },
    { "pc", 3.0856775814913673e16, "pársec (m)" }, { "Rtierra", 6371000, "radio medio de la Tierra (m)" }, { "Mtierra", 5.9722e24, "masa de la Tierra (kg)" }, { "Msol", 1.98847e30, "masa del Sol (kg)" },
};
BI(constante)
{
    NOUSO;
    if (na == 0) {
        for (size_t i = 0; i < sizeof CONSTANTES / sizeof CONSTANTES[0]; i++) m_emitir(m, "%-8s %-14.10g %s\n", CONSTANTES[i].n, CONSTANTES[i].v, CONSTANTES[i].d);
        return 0;
    }
    const char *n = v_texto(m, a[0], "constante");
    for (size_t i = 0; i < sizeof CONSTANTES / sizeof CONSTANTES[0]; i++) if (!strcmp(CONSTANTES[i].n, n)) RET(v_real(m, CONSTANTES[i].v));
    m_error(m, "constante: «%s» no existe (constante() sin argumentos las lista)", n);
}
/* tabla de funciones integradas (generada a partir de la lista de ayuda) */
const builtin_t motor_builtins[] = {
    { "sin", 1, 1, bi_sin, "sin(x): seno (x en radianes). Acepta matrices y complejos. Ej.: sin(%pi/6) da 0.5" },
    { "cos", 1, 1, bi_cos, "cos(x): coseno (radianes)." },
    { "tan", 1, 1, bi_tan, "tan(x): tangente (radianes)." },
    { "asin", 1, 1, bi_asin, "asin(x): arcoseno; fuera de [-1,1] devuelve un número complejo." },
    { "acos", 1, 1, bi_acos, "acos(x): arcocoseno." },
    { "atan", 1, 2, bi_atan, "atan(x) arcotangente; atan(y, x) arcotangente de dos argumentos (ángulo en el cuadrante correcto)." },
    { "atan2", 2, 2, bi_atan2, "atan2(y, x): ángulo del punto (x, y)." },
    { "sinh", 1, 1, bi_sinh, "sinh(x): seno hiperbólico." },
    { "cosh", 1, 1, bi_cosh, "cosh(x): coseno hiperbólico." },
    { "tanh", 1, 1, bi_tanh, "tanh(x): tangente hiperbólica." },
    { "asinh", 1, 1, bi_asinh, "asinh(x): argumento seno hiperbólico." },
    { "acosh", 1, 1, bi_acosh, "acosh(x): argumento coseno hiperbólico (complejo si x < 1)." },
    { "atanh", 1, 1, bi_atanh, "atanh(x): argumento tangente hiperbólica." },
    { "sec", 1, 1, bi_sec, "sec(x) = 1/cos(x)." },
    { "csc", 1, 1, bi_csc, "csc(x) = 1/sin(x)." },
    { "cot", 1, 1, bi_cot, "cot(x) = 1/tan(x)." },
    { "grados", 1, 1, bi_grados, "grados(x): pasa radianes a grados. Ej.: grados(%pi) da 180" },
    { "radianes", 1, 1, bi_radianes, "radianes(x): pasa grados a radianes." },
    { "exp", 1, 1, bi_exp, "exp(x): e elevado a x. Acepta complejos: exp(%i*%pi) da -1." },
    { "log", 1, 1, bi_log, "log(x): logaritmo natural; de un negativo da un complejo." },
    { "ln", 1, 1, bi_log, "ln(x): igual que log(x)." },
    { "log10", 1, 1, bi_log10, "log10(x): logaritmo decimal." },
    { "log2", 1, 1, bi_log2, "log2(x): logaritmo en base 2." },
    { "sqrt", 1, 1, bi_sqrt, "sqrt(x): raíz cuadrada; sqrt(-4) da 2i." },
    { "cbrt", 1, 1, bi_cbrt, "cbrt(x): raíz cúbica (también de negativos)." },
    { "abs", 1, 1, bi_abs, "abs(x): valor absoluto o módulo de un complejo." },
    { "real", 1, 1, bi_real, "real(z): parte real." },
    { "imag", 1, 1, bi_imag, "imag(z): parte imaginaria." },
    { "conj", 1, 1, bi_conj, "conj(z): conjugado." },
    { "angle", 1, 1, bi_angle, "angle(z): argumento (ángulo) de un complejo." },
    { "arg", 1, 1, bi_angle, "arg(z): igual que angle(z)." },
    { "complex", 2, 2, bi_complex, "complex(a, b): el número a + b*i." },
    { "floor", 1, 1, bi_floor, "floor(x): redondea hacia abajo." },
    { "ceil", 1, 1, bi_ceil, "ceil(x): redondea hacia arriba." },
    { "round", 1, 1, bi_round, "round(x): redondea al entero más cercano (los .5 se alejan del cero)." },
    { "fix", 1, 1, bi_fix, "fix(x): quita la parte decimal (hacia cero)." },
    { "int", 1, 1, bi_fix, "int(x): igual que fix(x)." },
    { "sign", 1, 1, bi_sign, "sign(x): -1, 0 o 1." },
    { "modulo", 2, 2, bi_modulo, "modulo(x, y): resto de x/y con el signo de x (como Scilab)." },
    { "mod", 2, 2, bi_modulo, "mod(x, y): igual que modulo(x, y)." },
    { "pmodulo", 2, 2, bi_pmodulo, "pmodulo(x, y): resto siempre positivo. Ej.: pmodulo(-1, 5) da 4" },
    { "hypot", 2, 2, bi_hypot, "hypot(x, y): raíz de x^2 + y^2 sin desbordar." },
    { "power", 2, 2, bi_power, "power(a, b): igual que a.^b" },
    { "gcd", 2, 2, bi_gcd, "gcd(a, b): máximo común divisor. Ej.: gcd(12, 18) da 6" },
    { "lcm", 2, 2, bi_lcm, "lcm(a, b): mínimo común múltiplo." },
    { "factorial", 1, 1, bi_factorial, "factorial(n): n!; hasta 170." },
    { "fact", 1, 1, bi_factorial, "fact(n): igual que factorial." },
    { "nchoosek", 2, 2, bi_nchoosek, "nchoosek(n, k): números combinatorios." },
    { "gamma", 1, 1, bi_gamma, "gamma(x): función gamma (gamma(n+1) = n!)." },
    { "erf", 1, 1, bi_erf, "erf(x): función de error." },
    { "isprime", 1, 1, bi_isprime, "isprime(n): verdadero si n es primo." },
    { "primes", 1, 1, bi_primes, "primes(n): los primos hasta n. Ej.: primes(20)" },
    { "factor", 1, 1, bi_factor, "factor(n): factores primos de n. Ej.: factor(360) da 2 2 2 3 3 5" },
    { "zeros", 0, 2, bi_zeros, "zeros(n), zeros(f, c): matriz de ceros." },
    { "ones", 0, 2, bi_ones, "ones(n), ones(f, c): matriz de unos." },
    { "eye", 0, 2, bi_eye, "eye(n), eye(f, c): matriz identidad." },
    { "rand", 0, 2, bi_rand, "rand(f, c): números aleatorios en [0,1). rand(\"seed\", n) fija la semilla." },
    { "randn", 0, 2, bi_randn, "randn(f, c): aleatorios con distribución normal (media 0, desviación 1)." },
    { "linspace", 2, 3, bi_linspace, "linspace(a, b, n): n puntos igualmente espaciados (100 por omisión)." },
    { "logspace", 2, 3, bi_logspace, "logspace(a, b, n): n puntos entre 10^a y 10^b." },
    { "size", 1, 2, bi_size, "size(A): [filas, columnas]; [f, c] = size(A); size(A, 1) o size(A, \"r\") filas; size(A, 2) o \"c\" columnas." },
    { "length", 1, 1, bi_length, "length(x): elementos de un vector, o letras de un texto." },
    { "numel", 1, 1, bi_numel, "numel(x): cantidad de elementos." },
    { "isempty", 1, 1, bi_isempty, "isempty(x): verdadero si está vacío." },
    { "isreal", 1, 1, bi_isreal, "isreal(x): verdadero si no tiene parte imaginaria." },
    { "isnan", 1, 1, bi_isnan, "isnan(x): marca los valores que no son un número." },
    { "isinf", 1, 1, bi_isinf, "isinf(x): marca los infinitos." },
    { "bool2s", 1, 1, bi_bool2s, "bool2s(b): pasa verdadero/falso a 1/0." },
    { "matrix", 2, 3, bi_matrix, "matrix(A, f, c): da otra forma a A leyendo por columnas. Ej.: matrix(1:6, 2, 3)" },
    { "diag", 1, 2, bi_diag, "diag(v): matriz diagonal; diag(A): diagonal de A." },
    { "triu", 1, 2, bi_triu, "triu(A): parte triangular superior." },
    { "tril", 1, 2, bi_tril, "tril(A): parte triangular inferior." },
    { "repmat", 2, 3, bi_repmat, "repmat(A, m, n): repite A en bloques." },
    { "fliplr", 1, 1, bi_fliplr, "fliplr(A): invierte el orden de las columnas." },
    { "flipud", 1, 1, bi_flipud, "flipud(A): invierte el orden de las filas." },
    { "transpose", 1, 1, bi_transpose, "transpose(A): igual que A.' " },
    { "sum", 1, 2, bi_sum, "sum(A): suma de todos los elementos; sum(A, \"r\") por columnas; sum(A, \"c\") por filas." },
    { "prod", 1, 2, bi_prod, "prod(A): producto de todos los elementos." },
    { "mean", 1, 2, bi_mean, "mean(A): media. mean(A, \"r\") por columnas." },
    { "median", 1, 2, bi_median, "median(A): mediana." },
    { "stdev", 1, 2, bi_stdev, "stdev(A): desviación típica (con n-1)." },
    { "std", 1, 2, bi_stdev, "std(A): igual que stdev." },
    { "variance", 1, 2, bi_variance, "variance(A): varianza (con n-1)." },
    { "var", 1, 2, bi_variance, "var(A): igual que variance." },
    { "max", 1, 2, bi_max, "max(A): el mayor; [m, k] = max(A) con su posición; max(a, b) elemento a elemento." },
    { "min", 1, 2, bi_min, "min(A): el menor; [m, k] = min(A) con su posición; min(a, b) elemento a elemento." },
    { "cumsum", 1, 2, bi_cumsum, "cumsum(v): suma acumulada." },
    { "cumprod", 1, 2, bi_cumprod, "cumprod(v): producto acumulado." },
    { "diff", 1, 1, bi_diff, "diff(v): diferencias entre elementos consecutivos." },
    { "any", 1, 1, bi_any, "any(x): verdadero si algún elemento no es cero." },
    { "all", 1, 1, bi_all, "all(x): verdadero si todos los elementos no son cero." },
    { "sort", 1, 3, bi_sort, "sort(x): ordena de mayor a menor (como Scilab); sort(x, \"g\", \"i\") de menor a mayor; [s, k] = sort(x) da también las posiciones." },
    { "gsort", 1, 3, bi_sort, "gsort(x): igual que sort(x)." },
    { "unique", 1, 1, bi_unique, "unique(x): valores distintos, ordenados." },
    { "find", 1, 1, bi_find, "find(cond): posiciones donde la condición es cierta. Ej.: find(x > 3)" },
    { "dot", 2, 2, bi_dot, "dot(a, b): producto escalar." },
    { "cross", 2, 2, bi_cross, "cross(a, b): producto vectorial de dos vectores de 3 componentes." },
    { "trapz", 1, 2, bi_trapz, "trapz(x, y): integral por trapecios de datos tabulados." },
    { "correl", 2, 2, bi_correl, "correl(x, y): coeficiente de correlación de Pearson." },
    { "cov", 2, 2, bi_cov, "cov(x, y): covarianza." },
    { "det", 1, 1, bi_det, "det(A): determinante de una matriz cuadrada." },
    { "trace", 1, 1, bi_trace, "trace(A): suma de la diagonal." },
    { "inv", 1, 1, bi_inv, "inv(A): inversa; da error si la matriz es singular." },
    { "rank", 1, 1, bi_rank, "rank(A): rango (por descomposición en valores singulares)." },
    { "pinv", 1, 1, bi_pinv, "pinv(A): pseudoinversa de Moore-Penrose." },
    { "cond", 1, 1, bi_cond, "cond(A): número de condición (cuanto más grande, peor condicionada la matriz)." },
    { "svd", 1, 1, bi_svd, "svd(A): valores singulares; [U, S, V] = svd(A) con A = U*S*V'." },
    { "qr", 1, 1, bi_qr, "[Q, R] = qr(A): descomposición QR (Q ortogonal, R triangular)." },
    { "lu", 1, 1, bi_lu, "[L, U, P] = lu(A): descomposición LU con pivote, P*A = L*U." },
    { "norm", 1, 2, bi_norm, "norm(x): norma 2 (euclídea); norm(x, 1), norm(x, \"inf\"), norm(A, \"fro\")." },
    { "spec", 1, 1, bi_spec, "spec(A): autovalores (columna, quizá complejos); [V, D] = spec(A): autovectores y matriz diagonal (matrices simétricas o con autovalores reales distintos)." },
    { "eig", 1, 1, bi_spec, "eig(A): igual que spec(A)." },
    { "roots", 1, 1, bi_roots, "roots(p): raíces del polinomio de coeficientes p (de mayor a menor grado). Ej.: roots([1 -3 2]) da 1 y 2" },
    { "poly", 1, 2, bi_poly, "poly(r): coeficientes del polinomio con raíces r (o el polinomio característico si r es una matriz cuadrada)." },
    { "polyval", 2, 2, bi_polyval, "polyval(p, x): evalúa el polinomio p en x." },
    { "polyder", 1, 1, bi_polyder, "polyder(p): derivada del polinomio." },
    { "polyint", 1, 2, bi_polyint, "polyint(p): integral del polinomio (constante 0)." },
    { "conv", 2, 2, bi_conv, "conv(p, q): producto de dos polinomios." },
    { "polyfit", 3, 3, bi_polyfit, "polyfit(x, y, n): ajuste por mínimos cuadrados de un polinomio de grado n; [p, r2] = polyfit(...) da también R^2." },
    { "reglin", 2, 2, bi_reglin, "[a, b, r2] = reglin(x, y): recta y = a*x + b por mínimos cuadrados." },
    { "interp1", 3, 4, bi_interp1, "interp1(x, y, xi, método): interpolación; método \"linear\", \"spline\" o \"nearest\"." },
    { "fsolve", 2, 3, bi_fsolve, "fsolve(x0, f): resuelve f(x) = 0 desde el valor inicial x0 (número o vector: sistemas de ecuaciones). f es una función o un texto en x. Ej.: fsolve(1, \"x^2-2\")" },
    { "fzero", 2, 2, bi_fzero, "fzero(f, [a b]): raíz de f en un intervalo donde cambia de signo (método de Brent); fzero(f, x0) la busca cerca de x0." },
    { "fminbnd", 3, 3, bi_fminbnd, "[x, fx] = fminbnd(f, a, b): mínimo de f en [a, b]." },
    { "fmaxbnd", 3, 3, bi_fmaxbnd, "[x, fx] = fmaxbnd(f, a, b): máximo de f en [a, b]." },
    { "extremos", 3, 4, bi_extremos, "extremos(f, a, b): todos los máximos y mínimos locales en [a, b]; cada fila es [x, f(x), tipo] con tipo -1 mínimo y +1 máximo." },
    { "derivative", 2, 3, bi_derivative, "derivative(f, x): derivada numérica en x (derivative(f, x, 2) para la segunda)." },
    { "intg", 3, 4, bi_intg, "intg(a, b, f): integral definida de f entre a y b (Gauss-Kronrod adaptativo). Admite %inf en los límites." },
    { "integral", 3, 4, bi_integral, "integral(f, a, b): igual que intg pero con la función primero." },
    { "integrate", 4, 4, bi_integrate, "integrate(\"x^2\", \"x\", 0, 1): integral de una expresión en la variable dada." },
    { "ode", 4, 7, bi_ode, "ode(y0, t0, t, f): resuelve y' = f(t, y) (Runge-Kutta 4/5 adaptativo) y da las columnas de y en los instantes t. Ej.: ode(1, 0, 0:0.5:2, \"y\")" },
    { "deff", 2, 2, bi_deff, "deff(\"y=f(x)\", \"x^2+1\"): define una función a partir de un texto." },
    { "disp", 1, 8, bi_disp, "disp(x): muestra un valor sin nombre." },
    { "printf", 1, 20, bi_printf, "printf(formato, ...): escribe con formato (%d %f %g %e %s). Ej.: printf(\"%d\\n\", 5)" },
    { "mprintf", 1, 20, bi_printf, "mprintf: igual que printf." },
    { "sprintf", 1, 20, bi_sprintf, "sprintf(formato, ...): devuelve el texto formateado." },
    { "msprintf", 1, 20, bi_sprintf, "msprintf: igual que sprintf." },
    { "string", 1, 1, bi_string, "string(x): pasa un número a texto." },
    { "rat", 1, 1, bi_rat, "rat(x): el número como fracción en texto. Ej.: rat(0.75) da 3/4" },
    { "upper", 1, 1, bi_upper, "upper(texto): a mayúsculas." },
    { "lower", 1, 1, bi_lower, "lower(texto): a minúsculas." },
    { "part", 2, 2, bi_part, "part(texto, posiciones): letras de un texto." },
    { "strrep", 3, 3, bi_strrep, "strrep(texto, buscar, poner): sustituye texto." },
    { "strcat", 1, 10, bi_strcat, "strcat(a, b, ...): une textos." },
    { "evstr", 1, 1, bi_evstr, "evstr(\"2+3\"): evalúa un texto como expresión." },
    { "execstr", 1, 1, bi_execstr, "execstr(texto): ejecuta órdenes guardadas en un texto." },
    { "exec", 1, 2, bi_exec, "exec(\"archivo.sce\"): ejecuta un script." },
    { "error", 1, 1, bi_error, "error(\"mensaje\"): detiene la ejecución con un error." },
    { "warning", 1, 1, bi_warning, "warning(\"mensaje\"): muestra un aviso." },
    { "clear", 0, 20, bi_clear, "clear x y: borra variables (sin argumentos, todas)." },
    { "clc", 0, 0, bi_clc, "clc: limpia la pantalla (en la ventana)." },
    { "who", 0, 0, bi_who, "who: lista las variables." },
    { "exists", 1, 1, bi_exists, "exists(\"x\"): verdadero si la variable existe." },
    { "isdef", 1, 1, bi_isdef, "isdef(\"x\"): verdadero si x es una variable o función." },
    { "quit", 0, 0, bi_quit, "quit: sale de Coruja." },
    { "exit", 0, 1, bi_quit, "exit: sale de Coruja." },
    { "nargin", 0, 0, bi_nargin, "nargin: dentro de una función, cuántos argumentos recibió." },
    { "nargout", 0, 0, bi_nargout, "nargout: dentro de una función, cuántos resultados se piden." },
    { "format", 0, 2, bi_format, "format(n): cifras al mostrar (2 a 17); format(\"frac\"): mostrar fracciones; format(\"decimal\") las quita; format(\"long\") 16 cifras." },
    { "tic", 0, 0, bi_tic, "tic: pone en marcha el cronómetro." },
    { "toc", 0, 0, bi_toc, "toc: segundos desde tic." },
    { "help", 0, 1, bi_help, "help nombre: ayuda de una función. help sin nombre da un resumen." },
    { "ayuda", 0, 1, bi_help, "ayuda nombre: igual que help." },
    { "apropos", 1, 1, bi_apropos, "apropos texto: busca funciones por nombre o descripción." },
    { "plot", 1, 12, bi_plot, "plot(x, y, \"r--\"): dibuja una curva (estilo opcional: color r g b k m c y; marca o x s; línea -- o :). plot(y) usa 1, 2, 3... como x." },
    { "plot2d", 1, 12, bi_plot, "plot2d(x, y): igual que plot." },
    { "fplot", 2, 3, bi_fplot, "fplot(f, [a b]): dibuja la función f (nombre o texto en x) en el intervalo, con zoom en la ventana." },
    { "fplot2d", 2, 3, bi_fplot, "fplot2d(x, f): dibuja f en los puntos x." },
    { "clf", 0, 0, bi_clf, "clf: borra el gráfico." },
    { "xdel", 0, 1, bi_clf, "xdel: borra el gráfico." },
    { "xtitle", 1, 3, bi_xtitle, "xtitle(título, etiqueta_x, etiqueta_y): títulos del gráfico." },
    { "title", 1, 1, bi_title, "title(texto): título del gráfico." },
    { "xlabel", 1, 1, bi_xlabel, "xlabel(texto): etiqueta del eje x." },
    { "ylabel", 1, 1, bi_ylabel, "ylabel(texto): etiqueta del eje y." },
    { "legend", 1, 12, bi_legend, "legend(\"a\", \"b\"): nombres de las curvas." },
    { "grid", 0, 1, bi_grid, "grid on / grid off: rejilla del gráfico." },
    { "xgrid", 0, 1, bi_grid, "xgrid: rejilla del gráfico." },
    { "axis", 1, 1, bi_axis, "axis([xmin xmax ymin ymax]): fija los límites; axis(\"auto\") los suelta." },
    { "marcar", 2, 3, bi_marcar, "marcar(x, y, \"texto\"): marca puntos (raíces, extremos) en el gráfico." },
    { "xs2png", 1, 2, bi_xs2png, "xs2png(0, \"archivo.png\"): guarda el gráfico como PNG." },
    { "hold", 0, 1, bi_nop, "hold on: los gráficos se acumulan siempre hasta clf." },
    { "figure", 0, 1, bi_nop, "figure: sin efecto (hay una sola figura)." },
    { "convertir", 3, 3, bi_convertir, "convertir(valor, \"de\", \"a\"): cambia de unidad. Unidades: m km cm mm in ft yd mi kg g lb oz s min h d l ml gal m2 ha acre km/h mph kn Pa bar atm psi J kJ cal kWh W kW hp rad deg N lbf C K F ... Ej.: convertir(100, \"km/h\", \"mph\")" },
    { "constante", 0, 1, bi_constante, "constante(\"c\"): constante física (c g G h hbar kB NA e me mp R sigma eps0 mu0 ...). constante() las lista." },
};
const int motor_n_builtins = (int)(sizeof motor_builtins / sizeof motor_builtins[0]);
