// SPDX-License-Identifier: GPL-2.0-or-later
/* inicio_datos.c - lo que el menú Inicio recuerda de cada cuenta (D540).
 *
 *   <casa>/.config/inicio.conf     fijar=<programa>      un programa anclado (en orden)
 *                                  uso=<programa> <n>     cuántas veces se abrió (los «más usados»)
 *   <casa>/.config/recientes       app<TAB>ruta           lo escribe la libsagui (diálogo de abrir y guardar de cada
 *                                  programa); la última línea es la más reciente
 *
 * Todo vive en la carpeta personal de la sesión (D340): al entrar otra cuenta se vuelve a leer. El kernel solo lee
 * «recientes»; los programas la escriben (libsagui/gui_arquivos.c). */
#include "gui.h"
#include "console.h"
#include "permisos.h"
#include "texto.h"
#include "vfs.h"
#include "memoria.h"

#define FIJ_MAX 24
#define USO_MAX 192
#define REC_MAX 64

static char fij[FIJ_MAX][IDATOS_CLAVE];
static int nfij;
#define ATA_MAX 6
static char ata[ATA_MAX][IDATOS_RUTA];   /* «nombre|ruta» de los accesos directos del escritorio */
static int nata;
static struct { char p[IDATOS_CLAVE]; uint16_t n; } uso[USO_MAX];
static int nuso;
static struct { char app[IDATOS_CLAVE]; char ruta[IDATOS_RUTA]; } rec[REC_MAX];   /* la más reciente primero */
static int nrec;
static bool cargado;

static void caminho(char *d, size_t n, const char *rel) { permisos_sessao_caminho(d, n, rel); }

static int numero(const char *s)
{
    int v = 0;
    while (*s == ' ') s++;
    for (; *s >= '0' && *s <= '9'; s++) { v = v * 10 + (*s - '0'); if (v > 60000) return 60000; }
    return v;
}

/* Recorre las líneas de un archivo de texto: k = clave (antes de '=' o del tabulador), v = el resto. */
static void para_cada_linha(const char *ruta, char sep, void (*f)(const char *k, const char *v))
{
    uint8_t *d = NULL;
    uint32_t tam = 0;
    if (vfs_ler_inteiro(ruta, &d, &tam) < 0 || !d) return;
    const char *p = (const char *)d, *fim = p + tam;
    while (p < fim) {
        const char *l = p, *le = p;
        while (le < fim && *le != '\n') le++;
        p = le < fim ? le + 1 : le;
        if (le > l && le[-1] == '\r') le--;
        const char *eq = l;
        while (eq < le && *eq != sep) eq++;
        if (l >= le || *l == '#' || eq >= le) continue;
        char k[IDATOS_CLAVE], v[IDATOS_RUTA];
        size_t nk = (size_t)(eq - l), nv = (size_t)(le - eq - 1);
        if (nk >= sizeof k || nv >= sizeof v) continue;
        txt_copia_n(k, l, nk + 1); k[nk] = 0;
        txt_copia_n(v, eq + 1, nv + 1); v[nv] = 0;
        f(k, v);
    }
    kfree(d);
}

static void linha_conf(const char *k, const char *v)
{
    if (!txt_compara(k, "fijar")) {
        if (nfij < FIJ_MAX && v[0] && txt_tamanho(v) < IDATOS_CLAVE) { txt_copia_n(fij[nfij], v, IDATOS_CLAVE); nfij++; }
    } else if (!txt_compara(k, "atajo")) {
        if (nata < ATA_MAX && v[0]) { txt_copia_n(ata[nata], v, IDATOS_RUTA); nata++; }
    } else if (!txt_compara(k, "uso")) {
        /* «uso=programa n»: el número va tras el último espacio */
        char p[IDATOS_CLAVE];
        int u = -1;
        for (int i = 0; v[i]; i++) if (v[i] == ' ') u = i;
        if (u <= 0 || u >= IDATOS_CLAVE || nuso >= USO_MAX) return;
        txt_copia_n(p, v, (size_t)u + 1); p[u] = 0;
        txt_copia_n(uso[nuso].p, p, IDATOS_CLAVE);
        uso[nuso].n = (uint16_t)numero(v + u + 1);
        nuso++;
    }
}

/* «recientes»: las más recientes están al final del archivo; aquí se guardan al revés. */
static void linha_rec(const char *k, const char *v)
{
    if (nrec >= REC_MAX) {   /* se descarta la más antigua (la última de la lista) */
        nrec = REC_MAX - 1;
    }
    for (int i = nrec; i > 0; i--) rec[i] = rec[i - 1];
    txt_copia_n(rec[0].app, k, IDATOS_CLAVE);
    txt_copia_n(rec[0].ruta, v, IDATOS_RUTA);
    nrec++;
}

void idatos_cargar(void)
{
    char c[CAMINHO_MAX];
    nfij = nuso = nrec = nata = 0;
    caminho(c, sizeof c, "/.config/inicio.conf");
    para_cada_linha(c, '=', linha_conf);
    caminho(c, sizeof c, "/.config/recientes");
    para_cada_linha(c, '\t', linha_rec);
    cargado = true;
}

/* Solo los documentos que siguen existiendo; quita los repetidos de la misma app. */
void idatos_recargar_recientes(void)
{
    char c[CAMINHO_MAX];
    nrec = 0;
    caminho(c, sizeof c, "/.config/recientes");
    para_cada_linha(c, '\t', linha_rec);
}

void idatos_guardar(void)
{
    static char t[FIJ_MAX * 40 + USO_MAX * 44 + ATA_MAX * 130 + 128];
    int n = snformatar(t, sizeof t, "# Menu Inicio (D540): programas anclados y veces que se abrio cada uno\n");
    for (int i = 0; i < nfij; i++) n += snformatar(t + n, sizeof t - (size_t)n, "fijar=%s\n", fij[i]);
    for (int i = 0; i < nata; i++) n += snformatar(t + n, sizeof t - (size_t)n, "atajo=%s\n", ata[i]);
    for (int i = 0; i < nuso && n < (int)sizeof t - 60; i++)
        if (uso[i].n) n += snformatar(t + n, sizeof t - (size_t)n, "uso=%s %d\n", uso[i].p, uso[i].n);
    char c[CAMINHO_MAX], tmp[CAMINHO_MAX];
    caminho(c, sizeof c, "/.config/inicio.conf");
    caminho(tmp, sizeof tmp, "/.config/inicio.conf.nuevo");
    int r = escrever_atomico(c, tmp, t, (uint32_t)n);
    if (r >= 0 && permisos_sessao_casa()[0])
        vfs_fixar_meta(c, (int32_t)permisos_uid_inicial(), (int32_t)permisos_sessao_gid(), -1);
    klog("[GUI] inicio datos guardados en %s (%d bytes): %d\n", c, n, r);
}

int idatos_nfijados(void) { if (!cargado) idatos_cargar(); return nfij; }
const char *idatos_fijado(int i) { return i >= 0 && i < nfij ? fij[i] : ""; }

bool idatos_es_fijado(const char *p)
{
    if (!cargado) idatos_cargar();
    for (int i = 0; i < nfij; i++) if (!txt_compara(fij[i], p)) return true;
    return false;
}

bool idatos_fijar(const char *p, bool si)
{
    if (!cargado) idatos_cargar();
    int k = -1;
    for (int i = 0; i < nfij; i++) if (!txt_compara(fij[i], p)) k = i;
    if (si) {
        if (k >= 0 || nfij >= FIJ_MAX || !p[0] || txt_tamanho(p) >= IDATOS_CLAVE) return false;
        txt_copia_n(fij[nfij++], p, IDATOS_CLAVE);
    } else {
        if (k < 0) return false;
        for (int i = k; i + 1 < nfij; i++) txt_copia_n(fij[i], fij[i + 1], IDATOS_CLAVE);
        nfij--;
    }
    idatos_guardar();
    klog("[GUI] inicio: %s %s (%d anclados)\n", si ? "anclado" : "desanclado", p, nfij);
    return true;
}

int idatos_uso(const char *p)
{
    if (!cargado) idatos_cargar();
    for (int i = 0; i < nuso; i++) if (!txt_compara(uso[i].p, p)) return uso[i].n;
    return 0;
}

void idatos_usar(const char *p)
{
    if (!cargado) idatos_cargar();
    int k = -1;
    for (int i = 0; i < nuso; i++) if (!txt_compara(uso[i].p, p)) k = i;
    if (k < 0) {
        if (nuso >= USO_MAX || txt_tamanho(p) >= IDATOS_CLAVE) return;
        k = nuso++;
        txt_copia_n(uso[k].p, p, IDATOS_CLAVE);
        uso[k].n = 0;
    }
    if (uso[k].n < 60000) uso[k].n++;
    idatos_guardar();
}

/* Los documentos recientes de un programa (app = el nombre de su ejecutable), el más reciente primero; app vacía = de todos. */
int idatos_recientes(const char *app, int max, const char **rutas)
{
    int n = 0;
    for (int i = 0; i < nrec && n < max; i++) {
        if (app && app[0] && txt_compara(rec[i].app, app)) continue;
        bool dup = false;
        for (int k = 0; k < n; k++) dup |= !txt_compara(rutas[k], rec[i].ruta);
        if (dup) continue;
        rutas[n++] = rec[i].ruta;
    }
    return n;
}

const char *idatos_app_de_reciente(const char *ruta)
{
    for (int i = 0; i < nrec; i++) if (!txt_compara(rec[i].ruta, ruta)) return rec[i].app;
    return "";
}

/* Los accesos directos del escritorio (D540): «nombre|ruta del programa». */
int idatos_natajos(void) { if (!cargado) idatos_cargar(); return nata; }
const char *idatos_atajo(int i) { return i >= 0 && i < nata ? ata[i] : ""; }

static const char *ruta_de_atajo(const char *e) { const char *r = e; for (; *e; e++) if (*e == '|') r = e + 1; return r; }

bool idatos_atajo_poner(const char *nombre, const char *ruta, bool si)
{
    if (!cargado) idatos_cargar();
    int k = -1;
    for (int i = 0; i < nata; i++) if (!txt_compara(ruta_de_atajo(ata[i]), ruta)) k = i;
    if (si) {
        if (k >= 0 || nata >= ATA_MAX || txt_tamanho(nombre) + txt_tamanho(ruta) + 2 >= IDATOS_RUTA) return false;
        char *d = ata[nata++];
        size_t n = txt_tamanho(nombre);
        txt_copia_n(d, nombre, n + 1);
        d[n] = '|';
        txt_copia_n(d + n + 1, ruta, IDATOS_RUTA - n - 1);
    } else {
        if (k < 0) return false;
        for (int i = k; i + 1 < nata; i++) txt_copia_n(ata[i], ata[i + 1], IDATOS_RUTA);
        nata--;
    }
    idatos_guardar();
    return true;
}
