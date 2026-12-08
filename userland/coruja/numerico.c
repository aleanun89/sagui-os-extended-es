// SPDX-License-Identifier: GPL-3.0-only
/* numerico.c - algoritmos numéricos puros de Coruja (D626). Escritos para este proyecto (no son de ninguna
 * biblioteca): LU con pivote parcial, SVD de Jacobi por un lado, QR de Householder, autovalores por Hessenberg y QR
 * complejo con desplazamiento de Wilkinson, Brent, Gauss-Kronrod 7-15, Dormand-Prince 5(4). */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "numerico.h"

#define EPS 2.220446049250313e-16

/* Memoria de trabajo. Por omisión malloc/free; el motor la pone a su arena (num_memoria) para que un error dentro de
 * una función del usuario (que sale con longjmp) no deje bloques sin liberar: el arena se vacía sola. */
static num_alloc_t g_alloc;
static void *g_ctx;
void num_memoria(num_alloc_t a, void *ctx) { g_alloc = a; g_ctx = ctx; }
static void *num_malloc(size_t n)
{
    if (!g_alloc) return malloc(n);
    return g_alloc(g_ctx, n);
}
static void *num_calloc(size_t n, size_t t)
{
    void *p = num_malloc(n * t);
    if (p && !g_alloc) memset(p, 0, n * t);
    return p;
}
static void num_free(void *p) { if (!g_alloc) free(p); }

static double absd(double x) { return x < 0 ? -x : x; }
static double signo_de(double a, double b) { a = absd(a); return b < 0 ? -a : a; }

/* ======================================================================= lineal */

int num_lu(double *a, int n, int *piv, int *signo)
{
    int s = 1;
    for (int k = 0; k < n; k++) {
        int p = k;
        double mx = absd(a[k * n + k]);
        for (int i = k + 1; i < n; i++) if (absd(a[i * n + k]) > mx) { mx = absd(a[i * n + k]); p = i; }
        piv[k] = p;
        if (mx == 0) { if (signo) *signo = s; return NUM_SINGULAR; }
        if (p != k) {
            for (int j = 0; j < n; j++) { double t = a[k * n + j]; a[k * n + j] = a[p * n + j]; a[p * n + j] = t; }
            s = -s;
        }
        for (int i = k + 1; i < n; i++) {
            double f = a[i * n + k] / a[k * n + k];
            a[i * n + k] = f;
            if (f != 0) for (int j = k + 1; j < n; j++) a[i * n + j] -= f * a[k * n + j];
        }
    }
    if (signo) *signo = s;
    return NUM_OK;
}

int num_resolver(const double *a, int n, const double *b, int k, double *x)
{
    double *lu = num_malloc(sizeof(double) * n * n);
    int *piv = num_malloc(sizeof(int) * n);
    if (!lu || !piv) { num_free(lu); num_free(piv); return NUM_ARGS; }
    memcpy(lu, a, sizeof(double) * n * n);
    int r = num_lu(lu, n, piv, NULL);
    if (r == NUM_OK) {
        for (int c = 0; c < k; c++) {
            for (int i = 0; i < n; i++) x[i * k + c] = b[i * k + c];
            for (int i = 0; i < n; i++) {
                int p = piv[i];
                if (p != i) { double t = x[i * k + c]; x[i * k + c] = x[p * k + c]; x[p * k + c] = t; }
            }
            for (int i = 1; i < n; i++) { double s = x[i * k + c]; for (int j = 0; j < i; j++) s -= lu[i * n + j] * x[j * k + c]; x[i * k + c] = s; }
            for (int i = n - 1; i >= 0; i--) {
                double s = x[i * k + c];
                for (int j = i + 1; j < n; j++) s -= lu[i * n + j] * x[j * k + c];
                x[i * k + c] = s / lu[i * n + i];
            }
        }
    }
    num_free(lu); num_free(piv);
    return r;
}

int num_inversa(const double *a, int n, double *inv)
{
    double *id = num_calloc((size_t)n * n, sizeof(double));
    if (!id) return NUM_ARGS;
    for (int i = 0; i < n; i++) id[i * n + i] = 1;
    int r = num_resolver(a, n, id, n, inv);
    num_free(id);
    return r;
}

double num_det(const double *a, int n)
{
    if (n == 0) return 1;
    double *lu = num_malloc(sizeof(double) * n * n);
    int *piv = num_malloc(sizeof(int) * n);
    int s = 1;
    double d = 0;
    if (lu && piv) {
        memcpy(lu, a, sizeof(double) * n * n);
        if (num_lu(lu, n, piv, &s) == NUM_OK) { d = s; for (int i = 0; i < n; i++) d *= lu[i * n + i]; }
    }
    num_free(lu); num_free(piv);
    return d;
}

void num_qr(const double *a, int m, int n, double *q, double *r)
{
    memcpy(r, a, sizeof(double) * m * n);
    for (int i = 0; i < m; i++) for (int j = 0; j < m; j++) q[i * m + j] = i == j;
    double *v = num_malloc(sizeof(double) * m);
    int pasos = m - 1 < n ? m - 1 : n;
    if (m <= n) pasos = m - 1;
    for (int k = 0; k < pasos && k < n; k++) {
        double nrm = 0;
        for (int i = k; i < m; i++) nrm += r[i * n + k] * r[i * n + k];
        nrm = sqrt(nrm);
        if (nrm == 0) continue;
        double alfa = r[k * n + k] > 0 ? -nrm : nrm;
        for (int i = 0; i < m; i++) v[i] = i < k ? 0 : r[i * n + k];
        v[k] -= alfa;
        double vv = 0;
        for (int i = k; i < m; i++) vv += v[i] * v[i];
        if (vv == 0) continue;
        for (int j = 0; j < n; j++) {
            double s = 0;
            for (int i = k; i < m; i++) s += v[i] * r[i * n + j];
            s = 2 * s / vv;
            for (int i = k; i < m; i++) r[i * n + j] -= s * v[i];
        }
        for (int i = 0; i < m; i++) {
            double s = 0;
            for (int j = k; j < m; j++) s += q[i * m + j] * v[j];
            s = 2 * s / vv;
            for (int j = k; j < m; j++) q[i * m + j] -= s * v[j];
        }
        for (int i = k + 1; i < m; i++) r[i * n + k] = 0;
    }
    num_free(v);
}

/* SVD de Jacobi por un lado (Hestenes) para m >= n. u: m x n (se sobrescribe), v: n x n. */
static int svd_jacobi(double *u, int m, int n, double *s, double *v)
{
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) v[i * n + j] = i == j;
    int barrido;
    for (barrido = 0; barrido < 60; barrido++) {
        int rotado = 0;
        for (int p = 0; p < n - 1; p++)
            for (int q = p + 1; q < n; q++) {
                double al = 0, be = 0, ga = 0;
                for (int i = 0; i < m; i++) { double up = u[i * n + p], uq = u[i * n + q]; al += up * up; be += uq * uq; ga += up * uq; }
                if (ga == 0 || absd(ga) <= 1e-14 * sqrt(al * be)) continue;
                rotado = 1;
                double zeta = (be - al) / (2 * ga);
                double t = signo_de(1, zeta) / (absd(zeta) + sqrt(1 + zeta * zeta));
                double c = 1 / sqrt(1 + t * t), sn = c * t;
                for (int i = 0; i < m; i++) { double up = u[i * n + p], uq = u[i * n + q]; u[i * n + p] = c * up - sn * uq; u[i * n + q] = sn * up + c * uq; }
                for (int i = 0; i < n; i++) { double vp = v[i * n + p], vq = v[i * n + q]; v[i * n + p] = c * vp - sn * vq; v[i * n + q] = sn * vp + c * vq; }
            }
        if (!rotado) break;
    }
    for (int j = 0; j < n; j++) {
        double nr = 0;
        for (int i = 0; i < m; i++) nr += u[i * n + j] * u[i * n + j];
        nr = sqrt(nr);
        s[j] = nr;
        if (nr > 0) for (int i = 0; i < m; i++) u[i * n + j] /= nr;
    }
    /* orden descendente (selección) */
    for (int a = 0; a < n - 1; a++) {
        int mx = a;
        for (int b = a + 1; b < n; b++) if (s[b] > s[mx]) mx = b;
        if (mx != a) {
            double t = s[a]; s[a] = s[mx]; s[mx] = t;
            for (int i = 0; i < m; i++) { t = u[i * n + a]; u[i * n + a] = u[i * n + mx]; u[i * n + mx] = t; }
            for (int i = 0; i < n; i++) { t = v[i * n + a]; v[i * n + a] = v[i * n + mx]; v[i * n + mx] = t; }
        }
    }
    return NUM_OK;
}

int num_svd(const double *a, int m, int n, double *u, double *s, double *v)
{
    if (m >= n) {
        memcpy(u, a, sizeof(double) * m * n);
        return svd_jacobi(u, m, n, s, v);
    }
    /* A' = U1 S V1'  ->  A = V1 S U1' */
    double *t = num_malloc(sizeof(double) * m * n), *u1 = num_malloc(sizeof(double) * n * m), *v1 = num_malloc(sizeof(double) * m * m);
    if (!t || !u1 || !v1) { num_free(t); num_free(u1); num_free(v1); return NUM_ARGS; }
    for (int i = 0; i < m; i++) for (int j = 0; j < n; j++) u1[j * m + i] = a[i * n + j];
    int r = svd_jacobi(u1, n, m, s, v1);
    for (int i = 0; i < m; i++) for (int j = 0; j < m; j++) u[i * m + j] = v1[i * m + j];
    for (int i = 0; i < n; i++) for (int j = 0; j < m; j++) v[i * m + j] = u1[i * m + j];
    num_free(t); num_free(u1); num_free(v1);
    return r;
}

int num_rango(const double *a, int m, int n)
{
    int p = m < n ? m : n;
    if (p == 0) return 0;
    double *u = num_malloc(sizeof(double) * m * p), *s = num_malloc(sizeof(double) * p), *v = num_malloc(sizeof(double) * n * p);
    int r = 0;
    if (u && s && v && num_svd(a, m, n, u, s, v) == NUM_OK) {
        double tol = (m > n ? m : n) * s[0] * EPS;
        for (int i = 0; i < p; i++) if (s[i] > tol) r++;
    }
    num_free(u); num_free(s); num_free(v);
    return r;
}

/* Mínimos cuadrados con la pseudoinversa (SVD): vale para sobredeterminados, subdeterminados y rango incompleto. */
int num_cuadrados_minimos(const double *a, int m, int n, const double *b, int k, double *x)
{
    int p = m < n ? m : n;
    double *u = num_malloc(sizeof(double) * m * p), *s = num_malloc(sizeof(double) * p), *v = num_malloc(sizeof(double) * n * p);
    if (!u || !s || !v) { num_free(u); num_free(s); num_free(v); return NUM_ARGS; }
    int r = num_svd(a, m, n, u, s, v);
    if (r == NUM_OK) {
        double tol = (m > n ? m : n) * (p ? s[0] : 0) * EPS;
        for (int c = 0; c < k; c++)
            for (int i = 0; i < n; i++) x[i * k + c] = 0;
        for (int c = 0; c < k; c++)
            for (int j = 0; j < p; j++) {
                if (s[j] <= tol) continue;
                double t = 0;
                for (int i = 0; i < m; i++) t += u[i * p + j] * b[i * k + c];
                t /= s[j];
                for (int i = 0; i < n; i++) x[i * k + c] += v[i * p + j] * t;
            }
    }
    num_free(u); num_free(s); num_free(v);
    return r;
}

int num_es_simetrica(const double *a, int n)
{
    double mx = 0;
    for (int i = 0; i < n * n; i++) if (absd(a[i]) > mx) mx = absd(a[i]);
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (absd(a[i * n + j] - a[j * n + i]) > 1e-12 * mx) return 0;
    return 1;
}

int num_autosimetrica(const double *a0, int n, double *val, double *vec)
{
    double *a = num_malloc(sizeof(double) * n * n);
    if (!a) return NUM_ARGS;
    memcpy(a, a0, sizeof(double) * n * n);
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) vec[i * n + j] = i == j;
    int barrido;
    for (barrido = 0; barrido < 100; barrido++) {
        double off = 0, dg = 0;
        for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) { if (i != j) off += a[i * n + j] * a[i * n + j]; else dg += a[i * n + i] * a[i * n + i]; }
        if (off <= 1e-30 * (dg + off) || off == 0) break;
        for (int p = 0; p < n - 1; p++)
            for (int q = p + 1; q < n; q++) {
                double apq = a[p * n + q];
                if (apq == 0) continue;
                double th = (a[q * n + q] - a[p * n + p]) / (2 * apq);
                double t = signo_de(1, th) / (absd(th) + sqrt(th * th + 1));
                double c = 1 / sqrt(t * t + 1), s = t * c;
                for (int k = 0; k < n; k++) { double akp = a[k * n + p], akq = a[k * n + q]; a[k * n + p] = c * akp - s * akq; a[k * n + q] = s * akp + c * akq; }
                for (int k = 0; k < n; k++) { double apk = a[p * n + k], aqk = a[q * n + k]; a[p * n + k] = c * apk - s * aqk; a[q * n + k] = s * apk + c * aqk; }
                for (int k = 0; k < n; k++) { double vp = vec[k * n + p], vq = vec[k * n + q]; vec[k * n + p] = c * vp - s * vq; vec[k * n + q] = s * vp + c * vq; }
            }
    }
    for (int i = 0; i < n; i++) val[i] = a[i * n + i];
    for (int i = 0; i < n - 1; i++) {
        int mn = i;
        for (int j = i + 1; j < n; j++) if (val[j] < val[mn]) mn = j;
        if (mn != i) {
            double t = val[i]; val[i] = val[mn]; val[mn] = t;
            for (int k = 0; k < n; k++) { t = vec[k * n + i]; vec[k * n + i] = vec[k * n + mn]; vec[k * n + mn] = t; }
        }
    }
    num_free(a);
    return barrido >= 100 ? NUM_NO_CONVERGE : NUM_OK;
}

/* ---- autovalores de una matriz real general: Hessenberg (Householder) + QR complejo con desplazamiento de Wilkinson ---- */
typedef struct { double r, i; } cx;
static cx cmk(double r, double i) { cx z = { r, i }; return z; }
static cx cadd(cx a, cx b) { return cmk(a.r + b.r, a.i + b.i); }
static cx csub(cx a, cx b) { return cmk(a.r - b.r, a.i - b.i); }
static cx cmul(cx a, cx b) { return cmk(a.r * b.r - a.i * b.i, a.r * b.i + a.i * b.r); }
static cx cconj(cx a) { return cmk(a.r, -a.i); }
static double cabs2(cx a) { return a.r * a.r + a.i * a.i; }
static double cmod(cx a) { return hypot(a.r, a.i); }
static cx cdivr(cx a, double d) { return cmk(a.r / d, a.i / d); }
static cx c_raiz(cx a)
{
    double m = cmod(a);
    if (m == 0) return cmk(0, 0);
    double r = sqrt((m + absd(a.r)) / 2);
    if (a.r >= 0) return cmk(r, a.i / (2 * r));
    return cmk(absd(a.i) / (2 * r), a.i < 0 ? -r : r);
}

int num_autovalores(const double *a0, int n, double *wr, double *wi)
{
    if (n == 0) return NUM_OK;
    if (n == 1) { wr[0] = a0[0]; wi[0] = 0; return NUM_OK; }
    double *h = num_malloc(sizeof(double) * n * n);
    double *v = num_malloc(sizeof(double) * n);
    if (!h || !v) { num_free(h); num_free(v); return NUM_ARGS; }
    memcpy(h, a0, sizeof(double) * n * n);
    /* reducción a Hessenberg superior con reflexiones de Householder */
    for (int k = 0; k < n - 2; k++) {
        double nrm = 0;
        for (int i = k + 1; i < n; i++) nrm += h[i * n + k] * h[i * n + k];
        nrm = sqrt(nrm);
        if (nrm == 0) continue;
        double alfa = h[(k + 1) * n + k] > 0 ? -nrm : nrm;
        for (int i = 0; i < n; i++) v[i] = i <= k ? 0 : h[i * n + k];
        v[k + 1] -= alfa;
        double vv = 0;
        for (int i = k + 1; i < n; i++) vv += v[i] * v[i];
        if (vv == 0) continue;
        for (int j = 0; j < n; j++) { double s = 0; for (int i = k + 1; i < n; i++) s += v[i] * h[i * n + j]; s = 2 * s / vv; for (int i = k + 1; i < n; i++) h[i * n + j] -= s * v[i]; }
        for (int i = 0; i < n; i++) { double s = 0; for (int j = k + 1; j < n; j++) s += h[i * n + j] * v[j]; s = 2 * s / vv; for (int j = k + 1; j < n; j++) h[i * n + j] -= s * v[j]; }
        for (int i = k + 2; i < n; i++) h[i * n + k] = 0;
    }
    cx *H = num_malloc(sizeof(cx) * n * n), *rot_c = num_malloc(sizeof(cx) * n), *rot_s = num_malloc(sizeof(cx) * n);
    if (!H || !rot_c || !rot_s) { num_free(h); num_free(v); num_free(H); num_free(rot_c); num_free(rot_s); return NUM_ARGS; }
    double norma = 0;
    for (int i = 0; i < n * n; i++) { H[i] = cmk(h[i], 0); norma += absd(h[i]); }
    num_free(h); num_free(v);
    int hi = n - 1, total = 0, res = NUM_OK;
    cx *eig = num_malloc(sizeof(cx) * n);
#define HH(i, j) H[(i) * n + (j)]
    while (hi >= 0 && res == NUM_OK) {
        int iter = 0;
        for (;;) {
            int l = hi;
            while (l > 0) {
                double s = cmod(HH(l - 1, l - 1)) + cmod(HH(l, l));
                if (s == 0) s = norma;
                if (cmod(HH(l, l - 1)) <= EPS * s) { HH(l, l - 1) = cmk(0, 0); break; }
                l--;
            }
            if (l == hi) { eig[hi] = HH(hi, hi); hi--; break; }
            if (++iter > 500 || ++total > 100000) { res = NUM_NO_CONVERGE; break; }
            cx a = HH(hi - 1, hi - 1), b = HH(hi - 1, hi), c = HH(hi, hi - 1), d = HH(hi, hi), mu;
            if (iter % 11 == 10) mu = cadd(d, cmk(cmod(c), 0));
            else {
                cx delta = cmk((a.r - d.r) / 2, (a.i - d.i) / 2);
                cx disc = c_raiz(cadd(cmul(delta, delta), cmul(b, c)));
                cx m1 = cadd(cmk((a.r + d.r) / 2, (a.i + d.i) / 2), disc), m2 = csub(cmk((a.r + d.r) / 2, (a.i + d.i) / 2), disc);
                mu = cmod(csub(m1, d)) < cmod(csub(m2, d)) ? m1 : m2;
            }
            for (int k = l; k <= hi; k++) HH(k, k) = csub(HH(k, k), mu);
            for (int k = l; k < hi; k++) {
                cx x = HH(k, k), y = HH(k + 1, k);
                double r = sqrt(cabs2(x) + cabs2(y));
                cx cc, ss;
                if (r == 0) { cc = cmk(1, 0); ss = cmk(0, 0); } else { cc = cdivr(x, r); ss = cdivr(y, r); }
                rot_c[k] = cc; rot_s[k] = ss;
                for (int j = k; j <= hi; j++) {
                    cx p = HH(k, j), q = HH(k + 1, j);
                    HH(k, j) = cadd(cmul(cconj(cc), p), cmul(cconj(ss), q));
                    HH(k + 1, j) = csub(cmul(cc, q), cmul(ss, p));
                }
            }
            for (int k = l; k < hi; k++) {
                cx cc = rot_c[k], ss = rot_s[k];
                int fin = k + 1 < hi ? k + 1 : hi;
                for (int i = l; i <= fin; i++) {
                    cx p = HH(i, k), q = HH(i, k + 1);
                    HH(i, k) = cadd(cmul(p, cc), cmul(q, ss));
                    HH(i, k + 1) = csub(cmul(q, cconj(cc)), cmul(p, cconj(ss)));
                }
            }
            for (int k = l; k <= hi; k++) HH(k, k) = cadd(HH(k, k), mu);
        }
    }
#undef HH
    if (res == NUM_OK) {
        for (int i = 0; i < n; i++) { wr[i] = eig[i].r; wi[i] = eig[i].i; }
        /* limpieza: imaginarios minúsculos a cero; pares conjugados exactos; orden por parte real */
        double esc = 0;
        for (int i = 0; i < n; i++) if (cmod(eig[i]) > esc) esc = cmod(eig[i]);
        for (int i = 0; i < n; i++) if (absd(wi[i]) <= 1e-9 * (esc > 1 ? esc : 1) && absd(wi[i]) <= 1e-7 * (absd(wr[i]) + 1e-300) + 1e-12 * esc) wi[i] = 0;
        char *usado = num_calloc(n, 1);
        for (int i = 0; i < n && usado; i++) {
            if (wi[i] == 0 || usado[i]) continue;
            int mejor = -1; double db = 1e300;
            for (int j = i + 1; j < n; j++) {
                if (usado[j] || wi[j] == 0) continue;
                double dd = absd(wr[i] - wr[j]) + absd(wi[i] + wi[j]);
                if (dd < db) { db = dd; mejor = j; }
            }
            usado[i] = 1;
            if (mejor >= 0) {
                usado[mejor] = 1;
                double r = (wr[i] + wr[mejor]) / 2, im = (absd(wi[i]) + absd(wi[mejor])) / 2;
                wr[i] = wr[mejor] = r; wi[i] = wi[i] > 0 ? im : -im; wi[mejor] = -wi[i];
            }
        }
        num_free(usado);
        for (int i = 1; i < n; i++) {
            double r = wr[i], im = wi[i]; int j = i - 1;
            while (j >= 0 && (wr[j] > r + 1e-12 * (1 + absd(r)) || (absd(wr[j] - r) <= 1e-12 * (1 + absd(r)) && wi[j] > im))) { wr[j + 1] = wr[j]; wi[j + 1] = wi[j]; j--; }
            wr[j + 1] = r; wi[j + 1] = im;
        }
    }
    num_free(H); num_free(rot_c); num_free(rot_s); num_free(eig);
    return res;
}

int num_raices(const double *coef, int n, double *wr, double *wi)
{
    int ini = 0;
    while (ini < n && coef[ini] == 0) ini++;
    int fin = n;
    while (fin > ini && coef[fin - 1] == 0) fin--;
    int cero = n - fin, g = fin - ini - 1;      /* raíces en cero y grado del resto */
    int k = 0;
    if (g > 0) {
        double *c = num_malloc(sizeof(double) * g * g);
        if (!c) return NUM_ARGS;
        memset(c, 0, sizeof(double) * g * g);
        for (int j = 0; j < g; j++) c[j] = -coef[ini + 1 + j] / coef[ini];
        for (int i = 1; i < g; i++) c[i * g + i - 1] = 1;
        int r = num_autovalores(c, g, wr, wi);
        num_free(c);
        if (r != NUM_OK) return r;
        k = g;
    }
    for (int i = 0; i < cero; i++) { wr[k] = 0; wi[k] = 0; k++; }
    return NUM_OK;
}

/* ======================================================================= una variable */

int num_brent_raiz(num_f1_t f, void *ctx, double a, double b, double tol, double *raiz)
{
    double fa = f(ctx, a), fb = f(ctx, b), c = a, fc = fa, d = b - a, e = d;
    if (fa == 0) { *raiz = a; return NUM_OK; }
    if (fb == 0) { *raiz = b; return NUM_OK; }
    if ((fa > 0) == (fb > 0)) return NUM_ARGS;
    for (int it = 0; it < 300; it++) {
        if ((fb > 0) == (fc > 0)) { c = a; fc = fa; d = e = b - a; }
        if (absd(fc) < absd(fb)) { a = b; b = c; c = a; fa = fb; fb = fc; fc = fa; }
        double tol1 = 2 * EPS * absd(b) + 0.5 * tol, xm = 0.5 * (c - b);
        if (absd(xm) <= tol1 || fb == 0) { *raiz = b; return NUM_OK; }
        if (absd(e) >= tol1 && absd(fa) > absd(fb)) {
            double s = fb / fa, p, q;
            if (a == c) { p = 2 * xm * s; q = 1 - s; }
            else {
                double qq = fa / fc, r = fb / fc;
                p = s * (2 * xm * qq * (qq - r) - (b - a) * (r - 1));
                q = (qq - 1) * (r - 1) * (s - 1);
            }
            if (p > 0) q = -q;
            p = absd(p);
            double m1 = 3 * xm * q - absd(tol1 * q), m2 = absd(e * q);
            if (2 * p < (m1 < m2 ? m1 : m2)) { e = d; d = p / q; } else { d = xm; e = d; }
        } else { d = xm; e = d; }
        a = b; fa = fb;
        b += absd(d) > tol1 ? d : signo_de(tol1, xm);
        fb = f(ctx, b);
    }
    *raiz = b;
    return NUM_NO_CONVERGE;
}

int num_buscar_raiz(num_f1_t f, void *ctx, double x0, double tol, double *raiz)
{
    double x = x0;
    for (int it = 0; it < 100; it++) {
        double fx = f(ctx, x);
        if (fx == 0) { *raiz = x; return NUM_OK; }
        double h = 1e-6 * (1 + absd(x));
        double d = (f(ctx, x + h) - f(ctx, x - h)) / (2 * h);
        if (!(absd(d) > 1e-300) || d != d) break;
        double dx = fx / d;
        double nx = x - dx;
        if (nx != nx || absd(nx) > 1e300) break;
        /* amortiguación si el paso empeora |f| */
        int k = 0;
        while (absd(f(ctx, nx)) > absd(fx) && k < 30) { dx /= 2; nx = x - dx; k++; }
        x = nx;
        if (absd(dx) <= tol * (1 + absd(x))) {
            if (absd(f(ctx, x)) <= 1e-6 * (1 + absd(fx))) { *raiz = x; return NUM_OK; }
            break;
        }
    }
    /* respaldo: buscar un cambio de signo cerca de x0 con ventanas crecientes y aplicar Brent */
    double w = 0.5 * (1 + absd(x0));
    for (int rep = 0; rep < 40; rep++, w *= 2) {
        double ant = x0 - w, fant = f(ctx, ant);
        for (int i = 1; i <= 100; i++) {
            double xi = x0 - w + 2 * w * i / 100.0, fi = f(ctx, xi);
            if (fi == fi && fant == fant && ((fant < 0) != (fi < 0) || fi == 0)) return num_brent_raiz(f, ctx, ant, xi, tol, raiz);
            ant = xi; fant = fi;
        }
    }
    return NUM_NO_CONVERGE;
}

int num_brent_minimo(num_f1_t f, void *ctx, double a, double b, double tol, double *xmin)
{
    const double c = 0.3819660112501051;
    if (a > b) { double t = a; a = b; b = t; }
    double v = a + c * (b - a), w = v, x = v, e = 0, d = 0, fx = f(ctx, x), fv = fx, fw = fx;
    for (int it = 0; it < 500; it++) {
        double xm = 0.5 * (a + b), tol1 = sqrt(EPS) * absd(x) + tol / 3, tol2 = 2 * tol1;
        if (absd(x - xm) <= tol2 - 0.5 * (b - a)) { *xmin = x; return NUM_OK; }
        int dorada = 1;
        if (absd(e) > tol1) {
            double r = (x - w) * (fx - fv), q = (x - v) * (fx - fw), p = (x - v) * q - (x - w) * r;
            q = 2 * (q - r);
            if (q > 0) p = -p;
            q = absd(q);
            r = e; e = d;
            if (absd(p) < absd(0.5 * q * r) && p > q * (a - x) && p < q * (b - x)) {
                d = p / q;
                double u = x + d;
                if (u - a < tol2 || b - u < tol2) d = signo_de(tol1, xm - x);
                dorada = 0;
            }
        }
        if (dorada) { e = x >= xm ? a - x : b - x; d = c * e; }
        double u = x + (absd(d) >= tol1 ? d : signo_de(tol1, d)), fu = f(ctx, u);
        if (fu <= fx) {
            if (u >= x) a = x; else b = x;
            v = w; w = x; x = u; fv = fw; fw = fx; fx = fu;
        } else {
            if (u < x) a = u; else b = u;
            if (fu <= fw || w == x) { v = w; w = u; fv = fw; fw = fu; }
            else if (fu <= fv || v == x || v == w) { v = u; fv = fu; }
        }
    }
    *xmin = x;
    return NUM_NO_CONVERGE;
}

double num_derivada(num_f1_t f, void *ctx, double x, int orden)
{
    enum { NIV = 7 };
    double T[NIV][NIV], h = 0.05 * (1 + absd(x));
    if (orden != 1 && orden != 2) return NAN;
    double f0 = f(ctx, x);
    for (int i = 0; i < NIV; i++, h /= 2) {
        if (orden == 1) T[i][0] = (f(ctx, x + h) - f(ctx, x - h)) / (2 * h);
        else T[i][0] = (f(ctx, x + h) - 2 * f0 + f(ctx, x - h)) / (h * h);
        double p = 4;
        for (int j = 1; j <= i; j++, p *= 4) T[i][j] = T[i][j - 1] + (T[i][j - 1] - T[i - 1][j - 1]) / (p - 1);
    }
    /* el valor con menor diferencia entre niveles consecutivos */
    double mejor = T[NIV - 1][NIV - 1], err = 1e300;
    for (int i = 1; i < NIV; i++) for (int j = 1; j <= i; j++) {
        double e = absd(T[i][j] - T[i][j - 1]) + absd(T[i][j] - T[i - 1][j - 1]);
        if (e < err) { err = e; mejor = T[i][j]; }
    }
    return mejor;
}

/* Gauss-Kronrod 7-15 */
static const double xgk[8] = { 0.991455371120812639206854697526329, 0.949107912342758524526189684047851, 0.864864423359769072789712788640926,
    0.741531185599394439863864773280788, 0.586087235467691130294144838258730, 0.405845151377397166906606412076961,
    0.207784955007898467600689403773245, 0.0 };
static const double wgk[8] = { 0.022935322010529224963732008058970, 0.063092092629978553290700663189204, 0.104790010322250183839876322541518,
    0.140653259715525918745189590510238, 0.169004726639267902826583426598550, 0.190350578064785409913256402421014,
    0.204432940075298892414161999234649, 0.209482141084727828012999174891714 };
static const double wg[4] = { 0.129484966168869693270611432679082, 0.279705391489276667901467771423780, 0.381830050505118944950369775488975,
    0.417959183673469387755102040816327 };

static void gk15(num_f1_t f, void *ctx, double a, double b, double *res, double *err)
{
    double c = 0.5 * (a + b), h = 0.5 * (b - a), fc = f(ctx, c);
    double rk = fc * wgk[7], rg = fc * wg[3];
    for (int j = 0; j < 7; j++) {
        double dx = h * xgk[j], f1 = f(ctx, c - dx), f2 = f(ctx, c + dx);
        rk += wgk[j] * (f1 + f2);
        if (j % 2 == 1) rg += wg[j / 2] * (f1 + f2);
    }
    *res = rk * h;
    *err = absd((rk - rg) * h);
}

typedef struct { num_f1_t f; void *ctx; double a; int modo; } tr_int_t;
static double f_trans(void *c, double t)
{
    tr_int_t *z = c;
    if (z->modo == 1) { double u = 1 - t; if (u <= 0) return 0; return z->f(z->ctx, z->a + t / u) / (u * u); }
    if (z->modo == 2) { double u = 1 - t; if (u <= 0) return 0; return z->f(z->ctx, z->a - t / u) / (u * u); }
    double u = 1 - t * t;
    if (u <= 0) return 0;
    return z->f(z->ctx, t / u) * (1 + t * t) / (u * u);
}

int num_integral(num_f1_t f, void *ctx, double a, double b, double tol, double *res, double *err)
{
    double sg = 1;
    if (a > b) { double t = a; a = b; b = t; sg = -1; }
    tr_int_t z = { f, ctx, 0, 0 };
    if (isinf(a) || isinf(b)) {
        if (isinf(a) && isinf(b)) { z.modo = 3; a = -1; b = 1; }
        else if (isinf(b)) { z.modo = 1; z.a = a; a = 0; b = 1; }
        else { z.modo = 2; z.a = b; a = 0; b = 1; }
        f = f_trans; ctx = &z;
    }
    enum { MAX = 1500 };
    double *ia = num_malloc(sizeof(double) * MAX * 4);
    if (!ia) return NUM_ARGS;
    double *ib = ia + MAX, *ir = ib + MAX, *ie = ir + MAX;
    int n = 1;
    ia[0] = a; ib[0] = b;
    gk15(f, ctx, a, b, &ir[0], &ie[0]);
    double R = ir[0], E = ie[0];
    int ok = NUM_OK;
    for (;;) {
        if (E <= tol * absd(R) || E <= tol * 1e-3) break;
        if (n >= MAX) { ok = NUM_NO_CONVERGE; break; }
        int w = 0;
        for (int i = 1; i < n; i++) if (ie[i] > ie[w]) w = i;
        double m = 0.5 * (ia[w] + ib[w]);
        if (m == ia[w] || m == ib[w]) { ok = NUM_NO_CONVERGE; break; }
        double r1, e1, r2, e2;
        gk15(f, ctx, ia[w], m, &r1, &e1);
        gk15(f, ctx, m, ib[w], &r2, &e2);
        ib[n] = ib[w]; ia[n] = m; ir[n] = r2; ie[n] = e2;
        ib[w] = m; ir[w] = r1; ie[w] = e1;
        n++;
        R = 0; E = 0;
        for (int i = 0; i < n; i++) { R += ir[i]; E += ie[i]; }
    }
    *res = sg * R;
    if (err) *err = E;
    num_free(ia);
    return ok;
}

/* ======================================================================= sistemas y EDO */

static double norma2(const double *v, int n) { double s = 0; for (int i = 0; i < n; i++) s += v[i] * v[i]; return sqrt(s); }

int num_sistema(num_fv_t f, void *ctx, int n, double *x, double tol)
{
    double *fx = num_malloc(sizeof(double) * n * 4), *J = num_malloc(sizeof(double) * n * n), *dx = num_malloc(sizeof(double) * n), *xn = num_malloc(sizeof(double) * n);
    if (!fx || !J || !dx || !xn) { num_free(fx); num_free(J); num_free(dx); num_free(xn); return NUM_ARGS; }
    double *f1 = fx + n, *f2 = fx + 2 * n, *neg = fx + 3 * n;
    int res = NUM_NO_CONVERGE;
    f(ctx, 0, x, fx);
    double nf = norma2(fx, n);
    for (int it = 0; it < 200; it++) {
        if (nf <= tol) { res = NUM_OK; break; }
        for (int j = 0; j < n; j++) {
            double h = 1e-7 * (1 + absd(x[j])), xj = x[j];
            x[j] = xj + h; f(ctx, 0, x, f1);
            x[j] = xj - h; f(ctx, 0, x, f2);
            x[j] = xj;
            for (int i = 0; i < n; i++) J[i * n + j] = (f1[i] - f2[i]) / (2 * h);
        }
        for (int i = 0; i < n; i++) neg[i] = -fx[i];
        if (num_resolver(J, n, neg, 1, dx) != NUM_OK) {
            /* Jacobiano singular: paso de mínimos cuadrados */
            if (num_cuadrados_minimos(J, n, n, neg, 1, dx) != NUM_OK) break;
        }
        double lam = 1, nn = nf;
        int k;
        for (k = 0; k < 40; k++) {
            for (int i = 0; i < n; i++) xn[i] = x[i] + lam * dx[i];
            f(ctx, 0, xn, f1);
            nn = norma2(f1, n);
            if (nn == nn && nn < nf) break;
            lam /= 2;
        }
        if (k == 40) break;
        memcpy(x, xn, sizeof(double) * n);
        memcpy(fx, f1, sizeof(double) * n);
        nf = nn;
    }
    if (res != NUM_OK && nf <= 1e-8 * (1 + norma2(x, n))) res = NUM_OK;
    num_free(fx); num_free(J); num_free(dx); num_free(xn);
    return res;
}

int num_ode45(num_fv_t f, void *ctx, int n, const double *y0, double t0, const double *ts, int nt,
              double rtol, double atol, double *salida)
{
    static const double c2 = 1.0 / 5, c3 = 3.0 / 10, c4 = 4.0 / 5, c5 = 8.0 / 9;
    static const double a21 = 1.0 / 5, a31 = 3.0 / 40, a32 = 9.0 / 40, a41 = 44.0 / 45, a42 = -56.0 / 15, a43 = 32.0 / 9,
        a51 = 19372.0 / 6561, a52 = -25360.0 / 2187, a53 = 64448.0 / 6561, a54 = -212.0 / 729,
        a61 = 9017.0 / 3168, a62 = -355.0 / 33, a63 = 46732.0 / 5247, a64 = 49.0 / 176, a65 = -5103.0 / 18656,
        b1 = 35.0 / 384, b3 = 500.0 / 1113, b4 = 125.0 / 192, b5 = -2187.0 / 6784, b6 = 11.0 / 84,
        e1 = 71.0 / 57600, e3 = -71.0 / 16695, e4 = 71.0 / 1920, e5 = -17253.0 / 339200, e6 = 22.0 / 525, e7 = -1.0 / 40;
    double *w = num_malloc(sizeof(double) * n * 10);
    if (!w) return NUM_ARGS;
    double *y = w, *k1 = w + n, *k2 = w + 2 * n, *k3 = w + 3 * n, *k4 = w + 4 * n, *k5 = w + 5 * n, *k6 = w + 6 * n, *k7 = w + 7 * n, *yt = w + 8 * n, *yn = w + 9 * n;
    memcpy(y, y0, sizeof(double) * n);
    double t = t0, h = 0;
    long pasos = 0;
    int res = NUM_OK;
    for (int idx = 0; idx < nt && res == NUM_OK; idx++) {
        double tf = ts[idx], dir = tf >= t ? 1 : -1;
        if (h == 0) { h = (tf - t) * 1e-2; if (h == 0) h = 1e-3; }
        h = dir * absd(h);
        while (dir * (tf - t) > 0) {
            if (++pasos > 2000000) { res = NUM_NO_CONVERGE; break; }
            int ultimo = 0;
            double hlib = h;
            if (dir * (t + h - tf) >= 0) { h = tf - t; ultimo = 1; }
            f(ctx, t, y, k1);
            for (int i = 0; i < n; i++) yt[i] = y[i] + h * a21 * k1[i];
            f(ctx, t + c2 * h, yt, k2);
            for (int i = 0; i < n; i++) yt[i] = y[i] + h * (a31 * k1[i] + a32 * k2[i]);
            f(ctx, t + c3 * h, yt, k3);
            for (int i = 0; i < n; i++) yt[i] = y[i] + h * (a41 * k1[i] + a42 * k2[i] + a43 * k3[i]);
            f(ctx, t + c4 * h, yt, k4);
            for (int i = 0; i < n; i++) yt[i] = y[i] + h * (a51 * k1[i] + a52 * k2[i] + a53 * k3[i] + a54 * k4[i]);
            f(ctx, t + c5 * h, yt, k5);
            for (int i = 0; i < n; i++) yt[i] = y[i] + h * (a61 * k1[i] + a62 * k2[i] + a63 * k3[i] + a64 * k4[i] + a65 * k5[i]);
            f(ctx, t + h, yt, k6);
            for (int i = 0; i < n; i++) yn[i] = y[i] + h * (b1 * k1[i] + b3 * k3[i] + b4 * k4[i] + b5 * k5[i] + b6 * k6[i]);
            f(ctx, t + h, yn, k7);
            double err = 0;
            for (int i = 0; i < n; i++) {
                double ei = h * (e1 * k1[i] + e3 * k3[i] + e4 * k4[i] + e5 * k5[i] + e6 * k6[i] + e7 * k7[i]);
                double sc = atol + rtol * (absd(y[i]) > absd(yn[i]) ? absd(y[i]) : absd(yn[i]));
                double q = absd(ei) / sc;
                if (q > err) err = q;
                if (yn[i] != yn[i]) err = 1e300;
            }
            if (err <= 1) {
                t = ultimo ? tf : t + h;
                memcpy(y, yn, sizeof(double) * n);
                double fac = err == 0 ? 5 : 0.9 * pow(err, -0.2);
                if (fac > 5) fac = 5;
                if (!ultimo) h *= fac; else h = hlib * (fac < 1 ? fac : 1);
            } else {
                double fac = 0.9 * pow(err, -0.2);
                if (!(fac > 0.1)) fac = 0.1;
                h *= fac;
                if (absd(h) < 1e-14 * (1 + absd(t))) { res = NUM_NO_CONVERGE; break; }
            }
        }
        for (int i = 0; i < n; i++) salida[i * nt + idx] = y[i];
    }
    num_free(w);
    return res;
}

/* ======================================================================= ajuste */

int num_polyfit(const double *x, const double *y, int n, int grado, double *coef)
{
    int m = grado + 1;
    double *A = num_malloc(sizeof(double) * n * m);
    if (!A) return NUM_ARGS;
    for (int i = 0; i < n; i++) { double p = 1; for (int j = m - 1; j >= 0; j--) { A[i * m + j] = p; p *= x[i]; } }
    int r = num_cuadrados_minimos(A, n, m, y, 1, coef);
    num_free(A);
    return r;
}

double num_polyval(const double *coef, int n, double x)
{
    double r = 0;
    for (int i = 0; i < n; i++) r = r * x + coef[i];
    return r;
}

int num_spline_natural(const double *x, const double *y, int n, double *y2)
{
    if (n < 3) { for (int i = 0; i < n; i++) y2[i] = 0; return NUM_OK; }
    double *u = num_malloc(sizeof(double) * n);
    if (!u) return NUM_ARGS;
    y2[0] = u[0] = 0;
    for (int i = 1; i < n - 1; i++) {
        double sig = (x[i] - x[i - 1]) / (x[i + 1] - x[i - 1]), p = sig * y2[i - 1] + 2;
        y2[i] = (sig - 1) / p;
        u[i] = (y[i + 1] - y[i]) / (x[i + 1] - x[i]) - (y[i] - y[i - 1]) / (x[i] - x[i - 1]);
        u[i] = (6 * u[i] / (x[i + 1] - x[i - 1]) - sig * u[i - 1]) / p;
    }
    y2[n - 1] = 0;
    for (int k = n - 2; k >= 0; k--) y2[k] = y2[k] * y2[k + 1] + u[k];
    num_free(u);
    return NUM_OK;
}

double num_spline_eval(const double *x, const double *y, const double *y2, int n, double xi)
{
    int lo = 0, hi = n - 1;
    while (hi - lo > 1) { int k = (hi + lo) >> 1; if (x[k] > xi) hi = k; else lo = k; }
    double h = x[hi] - x[lo], a = (x[hi] - xi) / h, b = (xi - x[lo]) / h;
    return a * y[lo] + b * y[hi] + ((a * a * a - a) * y2[lo] + (b * b * b - b) * y2[hi]) * (h * h) / 6;
}

int num_fraccion(double x, long qmax, double tol, long *p, long *q)
{
    if (x != x || isinf(x) || absd(x) > 1e9) return 0;
    double neg = x < 0 ? -1 : 1, ax = absd(x), r = ax;
    double p0 = 0, q0 = 1, p1 = 1, q1 = 0;
    for (int i = 0; i < 40; i++) {
        double fl = floor(r);
        double p2 = fl * p1 + p0, q2 = fl * q1 + q0;
        if (q2 > (double)qmax || p2 > 2e9) break;
        p0 = p1; q0 = q1; p1 = p2; q1 = q2;
        if (absd(p1 / q1 - ax) <= tol * (ax > 1 ? ax : 1)) { *p = (long)(neg * p1); *q = (long)q1; return 1; }
        double frac = r - fl;
        if (frac < 1e-15) break;
        r = 1 / frac;
    }
    return 0;
}
