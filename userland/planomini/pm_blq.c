// SPDX-License-Identifier: GPL-3.0-or-later
// PlanoMini, © 2026 Alejandro Anuncibay: prototipo original (C++/SDL) del mantenedor; versión nativa de SaguiOS.
/* pm_blq.c - bloques (BLOQUE/INSERTA) y formato de unidades de PlanoMini (D570). Un bloque es una lista de entidades con un
 * punto base; la inserción (E_INSERT) lo coloca con escala, giro y reflejo, y se reduce a las entidades del bloque
 * transformadas: por eso la pantalla, el PDF, el DXF y la referencia a objetos la entienden sin más. */
#include "pm.h"

pm_blq_t pm_blq[PM_BLQ_MAX];
int pm_nblq;

static int fallo(const char *t) { copia_texto(pm_erro, t, sizeof pm_erro); return -1; }

static bool igual_ci(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x = (char)(x - 32);
        if (y >= 'a' && y <= 'z') y = (char)(y - 32);
        if (x != y) return false;
    }
    return *a == *b;
}

int pm_blq_buscar(const char *nome) { for (int i = 0; i < pm_nblq; i++) if (igual_ci(pm_blq[i].nome, nome)) return i; return -1; }

static void blq_vaciar(pm_blq_t *b)
{
    for (int i = 0; i < b->n; i++) pm_ent_liberar(&b->e[i]);
    if (b->e) libera(b->e);
    b->e = NULL; b->n = 0;
}
void pm_blq_limpiar(void)
{
    for (int i = 0; i < pm_nblq; i++) blq_vaciar(&pm_blq[i]);
    memset(pm_blq, 0, sizeof pm_blq);
    pm_nblq = 0;
}
void pm_blq_borrar(int b)
{
    if (b < 0 || b >= pm_nblq) return;
    blq_vaciar(&pm_blq[b]);
    memmove(&pm_blq[b], &pm_blq[b + 1], (size_t)(pm_nblq - b - 1) * sizeof pm_blq[0]);
    pm_nblq--;
    memset(&pm_blq[pm_nblq], 0, sizeof pm_blq[0]);
}

/* ¿el bloque contiene (a cualquier profundidad) una inserción del bloque «nome»? */
static bool contiene(const pm_ent_t *ents, int n, const char *nome, int prof)
{
    if (prof > 6) return true;
    for (int i = 0; i < n; i++) {
        if (ents[i].tipo != E_INSERT) continue;
        if (igual_ci(ents[i].txt, nome)) return true;
        int b = pm_blq_buscar(ents[i].txt);
        if (b >= 0 && contiene(pm_blq[b].e, pm_blq[b].n, nome, prof + 1)) return true;
    }
    return false;
}

/* Nuevo bloque (o redefinición del que tenga ese nombre) con las entidades idx[0..n-1] del dibujo. */
int pm_blq_definir(const char *nome, double bx, double by, const int *idx, int n, bool borrar_orig)
{
    if (!nome[0]) return fallo("El bloque necesita un nombre");
    if (n < 1) return fallo("No hay objetos para el bloque");
    if (n > PM_BLQ_ENT) return fallo("Demasiados objetos para un bloque");
    pm_ent_t *nuevo = aloca((size_t)n * sizeof(pm_ent_t));
    if (!nuevo) return fallo("Sin memoria");
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (idx[i] < 0 || idx[i] >= pm_n) continue;
        pm_ent_clonar(&nuevo[k], &pm_ent[idx[i]]);
        nuevo[k].sel = 0;
        k++;
    }
    if (k == 0) { libera(nuevo); return fallo("No hay objetos para el bloque"); }
    if (contiene(nuevo, k, nome, 0)) {
        for (int i = 0; i < k; i++) pm_ent_liberar(&nuevo[i]);
        libera(nuevo);
        return fallo("Un bloque no puede contenerse a sí mismo");
    }
    int b = pm_blq_buscar(nome);
    if (b < 0) {
        if (pm_nblq >= PM_BLQ_MAX) { for (int i = 0; i < k; i++) pm_ent_liberar(&nuevo[i]); libera(nuevo); return fallo("Demasiados bloques"); }
        b = pm_nblq++;
        memset(&pm_blq[b], 0, sizeof pm_blq[b]);
        copia_texto(pm_blq[b].nome, nome, sizeof pm_blq[b].nome);
    } else blq_vaciar(&pm_blq[b]);
    pm_blq[b].e = nuevo; pm_blq[b].n = k; pm_blq[b].bx = bx; pm_blq[b].by = by;
    if (borrar_orig) {
        int ord[PM_BLQ_ENT];                      /* de mayor a menor, para que los índices no se muevan */
        for (int a = 0; a < n; a++) { int v = idx[a], q = a - 1; while (q >= 0 && ord[q] < v) { ord[q + 1] = ord[q]; q--; } ord[q + 1] = v; }
        for (int i = 0; i < n; i++) if (i == 0 || ord[i] != ord[i - 1]) pm_borrar(ord[i]);
    }
    return b;
}

void pm_blq_matriz(const pm_ent_t *ins, double *m)
{
    int bi = pm_blq_buscar(ins->txt);
    double bx = bi >= 0 ? pm_blq[bi].bx : 0, by = bi >= 0 ? pm_blq[bi].by : 0;
    double sc = ins->r > 0 ? ins->r : 1, c = gm_cos(ins->giro), s = gm_sin(ins->giro);
    bool ref = (ins->sub & 1) != 0;
    double a = sc * c, b = ref ? sc * s : -sc * s, cc = sc * s, d = ref ? -sc * c : sc * c;
    m[0] = a; m[1] = b; m[3] = cc; m[4] = d;
    m[2] = ins->p[0] - (a * bx + b * by);
    m[5] = ins->p[1] - (cc * bx + d * by);
}

int pm_explotar_inserta(int idx)
{
    if (idx < 0 || idx >= pm_n || pm_ent[idx].tipo != E_INSERT) return fallo("Hace falta una inserción de bloque");
    pm_ent_t ins;
    pm_ent_clonar(&ins, &pm_ent[idx]);
    int bi = pm_blq_buscar(ins.txt);
    if (bi < 0) { pm_ent_liberar(&ins); return fallo("El bloque ya no existe"); }
    double m[6];
    pm_blq_matriz(&ins, m);
    int antes = pm_n;
    for (int i = 0; i < pm_blq[bi].n; i++) {
        pm_ent_t t;
        pm_ent_clonar(&t, &pm_blq[bi].e[i]);
        pm_ent_transformar(&t, m);
        if (t.capa == 0 && t.color < 0 && ins.capa < pm_ncapa) t.capa = ins.capa;       /* la capa 0 hereda la de la inserción */
        if (t.color == COL_CAPA && ins.color != COL_CAPA && t.capa == ins.capa) t.color = ins.color;
        if (t.ltipo == LT_CAPA && ins.ltipo != LT_CAPA) t.ltipo = ins.ltipo;
        pm_anadir(&t);
        pm_ent_liberar(&t);
    }
    int nuevos = pm_n - antes;
    pm_ent_liberar(&ins);
    pm_borrar(idx);
    pm_explo_n = nuevos;
    return antes - 1;
}

/* ============================================================ unidades */

int pm_fmt_u(double v, char *s, int max)
{
    int prec = pm_uni_prec < 0 ? 0 : pm_uni_prec > 8 ? 8 : pm_uni_prec;
    if (pm_uni_fmt == 3) {
        bool neg = v < 0;
        if (neg) v = -v;
        int ex = 0;
        if (v > 0) { while (v >= 10 && ex < 300) { v /= 10; ex++; } while (v < 1 && ex > -300) { v *= 10; ex--; } }
        char m[32], t[64];
        pm_fmt(v, prec, m, sizeof m);
        formatar_texto(t, sizeof t, "%s%sE%s%d", neg ? "-" : "", m, ex < 0 ? "-" : "+", ex < 0 ? -ex : ex);
        copia_texto(s, t, (size_t)max);
        return (int)tam_texto(s);
    }
    if (pm_uni_fmt == 1 || pm_uni_fmt == 2) {                 /* ingeniería / arquitectura: una unidad = una pulgada */
        bool neg = v < 0;
        if (neg) v = -v;
        double pies = gm_floor(v / 12.0), pul = v - pies * 12.0;
        char t[80], q[32];
        if (pm_uni_fmt == 1) {
            pm_fmt(pul, prec, q, sizeof q);
            if (compara_texto(q, "12") == 0) { pies += 1; q[0] = '0'; q[1] = 0; }
            formatar_texto(t, sizeof t, "%s%d'-%s\"", neg ? "-" : "", (int)pies, q);
        } else {
            int den = 1 << (prec > 6 ? 6 : prec);
            double ent = gm_floor(pul);
            int num = (int)gm_floor((pul - ent) * den + 0.5);
            if (num >= den) { num = 0; ent += 1; }
            if (ent >= 12) { ent -= 12; pies += 1; }
            while (num && den > 1 && num % 2 == 0) { num /= 2; den /= 2; }
            if (num) formatar_texto(t, sizeof t, "%s%d'-%d %d/%d\"", neg ? "-" : "", (int)pies, (int)ent, num, den);
            else formatar_texto(t, sizeof t, "%s%d'-%d\"", neg ? "-" : "", (int)pies, (int)ent);
        }
        copia_texto(s, t, (size_t)max);
        return (int)tam_texto(s);
    }
    return pm_fmt(v, prec, s, max);
}

int pm_fmt_ang(double rad, char *s, int max)
{
    int prec = pm_ang_prec < 0 ? 0 : pm_ang_prec > 8 ? 8 : pm_ang_prec;
    char t[64], q[32];
    if (pm_ang_fmt == 2) { pm_fmt(rad, prec, q, sizeof q); formatar_texto(t, sizeof t, "%sr", q); }
    else if (pm_ang_fmt == 3) { pm_fmt(rad * 200.0 / PM_PI, prec, q, sizeof q); formatar_texto(t, sizeof t, "%sg", q); }
    else if (pm_ang_fmt == 1) {
        double g = rad * 180.0 / PM_PI;
        bool neg = g < 0;
        if (neg) g = -g;
        double gr = gm_floor(g), mi = (g - gr) * 60, mf = gm_floor(mi), se = (mi - mf) * 60;
        if (prec == 0 && se > 59.5) { se = 0; mf += 1; }
        if (mf >= 60) { mf -= 60; gr += 1; }
        char sec[24];
        pm_fmt(se, prec > 2 ? 2 : prec, sec, sizeof sec);
        formatar_texto(t, sizeof t, "%s%d\xB0%d'%s\"", neg ? "-" : "", (int)gr, (int)mf, sec);
    } else { pm_fmt(rad * 180.0 / PM_PI, prec, q, sizeof q); formatar_texto(t, sizeof t, "%s", q); }
    copia_texto(s, t, (size_t)max);
    return (int)tam_texto(s);
}

int pm_fmt_area(double v, char *s, int max) { return pm_fmt(v, pm_uni_prec < 0 ? 0 : pm_uni_prec > 8 ? 8 : pm_uni_prec, s, max); }
