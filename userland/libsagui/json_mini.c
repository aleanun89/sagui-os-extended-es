// SPDX-License-Identifier: GPL-2.0-or-later
/* json_mini.c - lector y escritor de JSON pequeños (D496). Ver json_mini.h. Sale de Arara (D465). */
#include "json_mini.h"

void jbuf_c(jbuf_t *b, const char *s, int n)
{
    if (b->err || n <= 0) return;
    if (b->n + n + 1 > b->cap) {
        int nc = b->cap ? b->cap * 2 : 4096;
        while (nc < b->n + n + 1) nc *= 2;
        char *np = realoca(b->p, (size_t)nc);
        if (!np) { b->err = true; return; }
        b->p = np; b->cap = nc;
    }
    memcpy(b->p + b->n, s, (size_t)n);
    b->n += n;
    b->p[b->n] = 0;
}
void jbuf_s(jbuf_t *b, const char *s) { jbuf_c(b, s, (int)tam_texto(s)); }
void jbuf_f(jbuf_t *b, const char *fmt, ...)
{
    char t[512];
    va_list ap;
    va_start(ap, fmt);
    int n = formatar_lista(t, sizeof t, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof t - 1) n = (int)sizeof t - 1;
    if (n > 0) jbuf_c(b, t, n);
}
void jbuf_cadena_n(jbuf_t *b, const char *s, int n, bool json)
{
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (json) {
            if (c == '"') jbuf_s(b, "\\\"");
            else if (c == '\\') jbuf_s(b, "\\\\");
            else if (c == '\n') jbuf_s(b, "\\n");
            else if (c == '\t') jbuf_s(b, "\\t");
            else if (c < 32) jbuf_f(b, "\\u%04x", c);
            else if (c < 128) jbuf_c(b, (const char *)&c, 1);
            else { char u[2] = { (char)(0xC0 | (c >> 6)), (char)(0x80 | (c & 0x3F)) }; jbuf_c(b, u, 2); }
        } else {
            if (c == '&') jbuf_s(b, "&amp;");
            else if (c == '<') jbuf_s(b, "&lt;");
            else if (c == '>') jbuf_s(b, "&gt;");
            else if (c == '"') jbuf_s(b, "&quot;");
            else if (c < 32) jbuf_s(b, " ");
            else if (c < 128) jbuf_c(b, (const char *)&c, 1);
            else { char u[2] = { (char)(0xC0 | (c >> 6)), (char)(0x80 | (c & 0x3F)) }; jbuf_c(b, u, 2); }
        }
    }
}
void jbuf_cadena(jbuf_t *b, const char *s, bool json) { jbuf_cadena_n(b, s, (int)tam_texto(s), json); }
void jbuf_color(jbuf_t *b, uint32_t c)
{
    if ((c >> 24) == 0xFF) jbuf_f(b, "\"#%06x\"", c & 0xFFFFFF);
    else jbuf_f(b, "\"#%08x\"", c);
}

/* ---------------------------------------------------------------- lector */

static int j_nodo(jm_t *j, int tipo, int v)
{
    if (j->nn >= j->cap) {
        int nc = j->cap ? j->cap * 2 : 256;
        jm_nodo_t *nn = realoca(j->n, sizeof(jm_nodo_t) * (size_t)nc);
        if (!nn) { j->err = true; return 0; }
        j->n = nn; j->cap = nc;
    }
    jm_nodo_t *q = &j->n[j->nn];
    q->tipo = tipo; q->v = v; q->hijo = -1; q->sig = -1; q->clave = -1;
    return j->nn++;
}
static bool j_reservar(jm_t *j, int mas)
{
    if (j->np + mas + 1 <= j->cpozo) return true;
    int nc = j->cpozo ? j->cpozo * 2 : 4096;
    while (nc < j->np + mas + 1) nc *= 2;
    char *np = realoca(j->pozo, (size_t)nc);
    if (!np) { j->err = true; return false; }
    j->pozo = np; j->cpozo = nc;
    return true;
}
static void j_blancos(jm_t *j) { while (j->s[j->i] == ' ' || j->s[j->i] == '\n' || j->s[j->i] == '\r' || j->s[j->i] == '\t') j->i++; }
static int j_hex(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* Cadena JSON (UTF-8) -> Latin-1 directo en el pozo; devuelve el desplazamiento, o -1. */
static int j_cadena(jm_t *j)
{
    if (j->s[j->i] != '"') { j->err = true; return -1; }
    j->i++;
    int ini = j->np;
    while (j->s[j->i] && j->s[j->i] != '"') {
        unsigned char c = (unsigned char)j->s[j->i++];
        int ch = c;
        if (c == '\\') {
            char e = j->s[j->i++];
            if (e == 'n') ch = '\n'; else if (e == 't') ch = '\t'; else if (e == 'r') ch = '\r';
            else if (e == 'u') {
                int v = 0;
                for (int k = 0; k < 4; k++) { int h = j_hex(j->s[j->i]); if (h < 0) { j->err = true; return -1; } v = v * 16 + h; j->i++; }
                ch = v <= 0xFF ? v : '?';
            } else ch = (unsigned char)e;
        } else if (c >= 0xC0 && c < 0xE0 && ((unsigned char)j->s[j->i] & 0xC0) == 0x80) {
            ch = ((c & 0x1F) << 6) | ((unsigned char)j->s[j->i++] & 0x3F);
            if (ch > 0xFF) ch = '?';
        } else if (c >= 0xE0) {                          /* otros caracteres Unicode: no caben en Latin-1 */
            int extra = c >= 0xF0 ? 3 : 2;
            while (extra-- > 0 && ((unsigned char)j->s[j->i] & 0xC0) == 0x80) j->i++;
            ch = '?';
        }
        if (!j_reservar(j, 2)) return -1;
        j->pozo[j->np++] = (char)ch;
    }
    if (j->s[j->i] != '"') { j->err = true; return -1; }
    j->i++;
    if (!j_reservar(j, 2)) return -1;
    j->pozo[j->np++] = 0;
    return ini;
}

static int j_valor(jm_t *j)
{
    if (j->err || j->prof > 12) { j->err = true; return 0; }
    j_blancos(j);
    char c = j->s[j->i];
    if (c == '"') { int o = j_cadena(j); return j_nodo(j, JM_CAD, o); }
    if (c == '{' || c == '[') {
        bool obj = c == '{';
        char cierre = obj ? '}' : ']';
        int me = j_nodo(j, obj ? JM_OBJ : JM_ARR, 0);
        j->i++; j->prof++;
        int ult = -1;
        for (;;) {
            j_blancos(j);
            if (j->s[j->i] == cierre) { j->i++; break; }
            if (!j->s[j->i]) { j->err = true; break; }
            int clave = -1;
            if (obj) {
                clave = j_cadena(j);
                j_blancos(j);
                if (j->s[j->i] != ':') { j->err = true; break; }
                j->i++;
            }
            int h = j_valor(j);
            if (j->err) break;
            j->n[h].clave = clave;
            if (ult < 0) j->n[me].hijo = h; else j->n[ult].sig = h;
            ult = h;
            j_blancos(j);
            if (j->s[j->i] == ',') j->i++;
            else if (j->s[j->i] != cierre) { j->err = true; break; }
        }
        j->prof--;
        return me;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        int neg = 0, v = 0;
        if (c == '-') { neg = 1; j->i++; }
        while (j->s[j->i] >= '0' && j->s[j->i] <= '9') { if (v < 100000000) v = v * 10 + (j->s[j->i] - '0'); j->i++; }
        if (j->s[j->i] == '.') { j->i++; while (j->s[j->i] >= '0' && j->s[j->i] <= '9') j->i++; }
        if (j->s[j->i] == 'e' || j->s[j->i] == 'E') { j->i++; if (j->s[j->i] == '+' || j->s[j->i] == '-') j->i++; while (j->s[j->i] >= '0' && j->s[j->i] <= '9') j->i++; }
        return j_nodo(j, JM_INT, neg ? -v : v);
    }
    if (comeca_com(j->s + j->i, "true")) { j->i += 4; return j_nodo(j, JM_BOOL, 1); }
    if (comeca_com(j->s + j->i, "false")) { j->i += 5; return j_nodo(j, JM_BOOL, 0); }
    if (comeca_com(j->s + j->i, "null")) { j->i += 4; return j_nodo(j, JM_NULO, 0); }
    j->err = true;
    return 0;
}

bool jm_leer(jm_t *j, const char *texto)
{
    memset(j, 0, sizeof *j);
    j->s = texto;
    j->raiz = j_valor(j);
    return !j->err;
}
void jm_liberar(jm_t *j) { libera(j->n); libera(j->pozo); memset(j, 0, sizeof *j); }

int jm_buscar(const jm_t *j, int obj, const char *clave)
{
    if (obj < 0 || j->n[obj].tipo != JM_OBJ) return -1;
    for (int h = j->n[obj].hijo; h >= 0; h = j->n[h].sig) if (j->n[h].clave >= 0 && compara_texto(j->pozo + j->n[h].clave, clave) == 0) return h;
    return -1;
}
int jm_int(const jm_t *j, int obj, const char *clave, int defecto)
{
    int h = jm_buscar(j, obj, clave);
    return h >= 0 && (j->n[h].tipo == JM_INT || j->n[h].tipo == JM_BOOL) ? j->n[h].v : defecto;
}
const char *jm_cad(const jm_t *j, int obj, const char *clave, const char *defecto)
{
    int h = jm_buscar(j, obj, clave);
    return h >= 0 && j->n[h].tipo == JM_CAD ? j->pozo + j->n[h].v : defecto;
}
uint32_t jm_color(const jm_t *j, int obj, const char *clave, uint32_t defecto)
{
    const char *s = jm_cad(j, obj, clave, NULL);
    if (!s || s[0] != '#') return defecto;
    int n = (int)tam_texto(s) - 1;
    uint32_t v = 0;
    for (int i = 1; s[i]; i++) { int h = j_hex(s[i]); if (h < 0) return defecto; v = v * 16 + (uint32_t)h; }
    if (n == 6) return 0xFF000000u | v;
    if (n == 8) return v;
    return defecto;
}
int jm_tipo(const jm_t *j, int n) { return n >= 0 && n < j->nn ? j->n[n].tipo : JM_NULO; }
int jm_hijo(const jm_t *j, int n) { return n >= 0 && n < j->nn ? j->n[n].hijo : -1; }
int jm_sig(const jm_t *j, int n) { return n >= 0 && n < j->nn ? j->n[n].sig : -1; }
const char *jm_texto(const jm_t *j, int n) { return n >= 0 && n < j->nn && j->n[n].tipo == JM_CAD ? j->pozo + j->n[n].v : ""; }
int jm_valor(const jm_t *j, int n) { return n >= 0 && n < j->nn ? j->n[n].v : 0; }
