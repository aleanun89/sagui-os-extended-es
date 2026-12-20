// SPDX-License-Identifier: GPL-3.0-only
/* area_trabalho.c - el fondo, la mascota, los íconos y el menú del
 * escritorio (H20, H28, D051, D066).
 *
 * El fondo no cambia: se dibuja una vez en una superficie guardada (degradado
 * verde, amarillo y azul, el sagui en la esquina y los íconos), y en cada
 * redibujado sólo se copia la parte necesaria. La barra superior (barra.c) se
 * dibuja por encima, porque el reloj y las tareas cambian. */
#include "gui.h"
#include "aparencia.h"
#include "bootinfo.h"
#include "permisos.h"
#include "idioma.h"
#include "arte.h"
#include "console.h"
#include "memoria.h"
#include "processo.h"
#include "relogio.h"
#include "texto.h"
#include "versao.h"
#include "video.h"
#include "telas.h"
#include "disco.h"
#include "montagem.h"
#include "sistema.h"
#include "modos_video.h"
#include "vfs.h"
#include "montagem.h"
#include "teclado.h"
#include "mouse.h"
#include "cristal.h"

static uint32_t *fundo;
static uint32_t *base;   /* la imagen de fondo elegida (v5.2), del tamaño de la pantalla; NULL = degradado */
static int larg, alt;

typedef struct {
    const char *nome;
    const char *programa;
    const desenho_t *desenho;
    const char *chave;   /* clave estable en escritorio.conf (ASCII, minúsculas) */
    int tipo;            /* para ordenar por tipo: 0 carpetas y unidades, 1 documentos, 2 programas (D268) */
} icone_t;

/* D540: seis huecos para los accesos directos que crea el menú Inicio (clic derecho en un programa); los rellena
 * area_atajos_sincronizar() con lo que hay en inicio.conf de la cuenta. Van los últimos: no mueven a los demás. */
#define N_ATAJOS 6
static char atajo_nome[N_ATAJOS][48], atajo_prog[N_ATAJOS][CAMINHO_MAX];
static bool atajo_on[N_ATAJOS];
static icone_t icones[] = {
    { N_("Archivos"),    "/bin/arquivos",    &arte_icone_arquivos,   "archivos",  0 },
    { N_("Terminal"),    "/bin/terminal",    &arte_icone_terminal,   "terminal",  2 },
    { N_("Editor"),      "/bin/editor",      &arte_icone_editor,     "editor",    1 },
    { N_("Calculadora"), "/bin/calculadora", &arte_icone_calculadora, "calculadora", 2 },
    { N_("Banana"),      "/apps/bin/banana",      &arte_icone_banana,     "banana",    2 },
    { N_("Sagui 3D"),    "/apps/bin/sagui3d",     &arte_icone_sagui3d,    "sagui3d",   2 },   /* bonus B4 */
    { N_("Acerca de"),   "/bin/sobre-o-sistema",   &arte_icone_sobre, "acerca",   2 },
    { N_("Pendrive"),    "/bin/arquivos",    &arte_icone_pendrive,   "pendrive",  0 },   /* sólo aparece con un pendrive conectado (H34) */
    { N_("Tareas"),      "/bin/tareas",      &arte_icone_tarefas,    "tareas",    2 },   /* segunda columna (D043) */
    { N_("Visor"),       "/bin/visor",       &arte_icone_visor,      "visor",     1 },   /* "Visor de imágenes" (D055): el nombre entero chocaría con el de la columna 1 */
    { N_("Paint"),       "/apps/bin/paint",       &arte_icone_paint,      "paint",     1 },   /* D056 */
    { N_("CHIP-8"),      "/apps/bin/chip8",       &arte_icone_chip8,      "chip8",     2 },   /* D070 */
    { N_("Configuración"), "/bin/configuracion", &arte_icone_configuracion, "configuracion", 2 },   /* D112 */
    { N_("Discos"),      "/bin/discos",      &arte_icone_discos,     "discos",    0 },   /* D121: sin argumentos y con salida no-terminal abre la ventana */
    /* D318: solo en el modo en vivo (arrancado de un pendrive o de un CD): el asistente de instalación
     * (sin argumentos y fuera del Terminal, «instalar» abre el asistente). El último: no mueve a los demás. */
    { N_("Instalar SaguiOS"), "/bin/instalar", &arte_icone_discos,   "instalar",  2 },
    { atajo_nome[0], atajo_prog[0], &arte_inicio, "atajo0", 2 }, { atajo_nome[1], atajo_prog[1], &arte_inicio, "atajo1", 2 },
    { atajo_nome[2], atajo_prog[2], &arte_inicio, "atajo2", 2 }, { atajo_nome[3], atajo_prog[3], &arte_inicio, "atajo3", 2 },
    { atajo_nome[4], atajo_prog[4], &arte_inicio, "atajo4", 2 }, { atajo_nome[5], atajo_prog[5], &arte_inicio, "atajo5", 2 },
};
#define QTD_ICONES (int)(sizeof icones / sizeof icones[0])
#define ICONE_PENDRIVE 7
#define ICONE_ATAJO0 (QTD_ICONES - N_ATAJOS)
#define ICONE_INSTALAR (ICONE_ATAJO0 - 1)
static bool pendrive_visivel;
static bool instalar_visivel;   /* D318: se decide al arrancar el escritorio */
static char nome_pendrive[24] = "Pendrive";

/* D324: los iconos de programas que viven en /apps (la partición SAGUI-APPS) solo se ven si el
 * ejecutable está: sin la partición se ocultan, como sus entradas del menú Inicio (D194). */
static bool icone_visivel(int i)
{
    if (i == ICONE_PENDRIVE) return pendrive_visivel;
    if (i == ICONE_INSTALAR) return instalar_visivel;   /* D318 */
    if (i >= ICONE_ATAJO0) return atajo_on[i - ICONE_ATAJO0];   /* D540 */
    const char *p = icones[i].programa;
    if (!(p[0] == '/' && p[1] == 'a' && p[2] == 'p' && p[3] == 'p' && p[4] == 's' && p[5] == '/')) return true;
    /* Se consulta el VFS como mucho una vez por segundo: esta función se llama muchas veces por dibujo. */
    static bool vis[32], vis_ok[32];
    static uint32_t vis_t[32];
    uint32_t t = relogio_tiques();
    if (i < 32) {
        if (vis_ok[i] && (uint32_t)(t - vis_t[i]) < 100) return vis[i];
        vis[i] = vfs_existe_arquivo(p); vis_ok[i] = true; vis_t[i] = t;
        return vis[i];
    }
    return vfs_existe_arquivo(p);
}
#define ICONE_X 20
#define ICONE_Y0 (BARRA_SUPERIOR + 16)
#define ICONE_PASSO 84
#define ICONE_L 96
#define ICONE_A 88

/* Cuántos íconos caben en una columna (los demás van a la columna de al lado):
 * 8 en 768 líneas, como siempre; depende de la altura porque la pantalla puede
 * cambiar de modo (D059). */
/* D290: con varias pantallas, los iconos y la mascota viven en la principal (la del origen). */
static void prim_tam(int *l, int *a) { telas_principal_rect(l, a); }

static int icones_por_coluna(void)
{
    int pl, pa;
    prim_tam(&pl, &pa);
    int n = (pa - ICONE_Y0) / ICONE_PASSO;
    return n < 1 ? 1 : n;
}

int area_qtd_icones(void) { return QTD_ICONES; }

/* ---- Casillas, selección y orden de los iconos (D268, mejora 101) ----
 *
 * Cada icono ocupa una casilla (columna, fila) de una rejilla de ICONE_L+8 por ICONE_PASSO
 * píxeles. «ic_*» es la casilla efectiva en esta resolución; «id_*» es la que la persona pidió
 * (la que se guarda): si al cambiar de modo (D059) todas siguen cabiendo, se usan tal cual, y si no
 * se recolocan todas respetando el orden relativo (columna a columna). Mientras nadie toque nada
 * («manual» falso) valen las casillas de siempre, por índice. */
#define CEL_L (ICONE_L + 8)
#define N_ICONES ((int)(sizeof icones / sizeof icones[0]))
enum { ORD_MANUAL, ORD_NOMBRE, ORD_TIPO, ORD_FECHA };
static int ic_c[sizeof icones / sizeof icones[0]], ic_f[sizeof icones / sizeof icones[0]];
static int id_c[sizeof icones / sizeof icones[0]], id_f[sizeof icones / sizeof icones[0]];
static bool manual;            /* hay casillas guardadas o movidas a mano */
static int criterio;           /* ORD_* */
static bool automatica;        /* organización automática: se reordena tras cada cambio */
static bool sel[sizeof icones / sizeof icones[0]];
static bool foco_esc;          /* el teclado es del escritorio (flechas e Intro) */
static int foco_ic = -1;
/* Arrastre: 1 = pulsado sobre un icono (aún sin mover), 2 = moviendo iconos, 3 = rectángulo de selección. */
static int arr_estado, arr_ic, arr_x0, arr_y0, arr_dc, arr_df;
static bool arr_sozinho;       /* pulsó un icono ya seleccionado de un grupo: al soltar sin mover queda solo él */
static bool banda_vis;
static int banda_x0, banda_y0, banda_x1, banda_y1;
static bool sel_base[sizeof icones / sizeof icones[0]];
static bool arr_ctrl;
/* D340: en la carpeta personal de la sesión (/home/.config para la cuenta principal). */
static char conf_escritorio[CAMINHO_MAX] = "/home/.config/escritorio.conf";
static char conf_novo[CAMINHO_MAX] = "/home/.config/escritorio.conf.nuevo";
#define CONF_ESCRITORIO conf_escritorio
#define CONF_NOVO       conf_novo

static int colunas(void)
{
    int pl, pa;
    prim_tam(&pl, &pa);
    int n = (pl - ICONE_X) / CEL_L;
    return n < 1 ? 1 : n;
}

static bool cel_valida(int c, int f) { return c >= 0 && c < colunas() && f >= 0 && f < icones_por_coluna(); }

/* Rectángulo de la casilla (c, f). */
static void cel_rect(int c, int f, int *x, int *y)
{
    *x = ICONE_X + c * CEL_L;
    *y = ICONE_Y0 + f * ICONE_PASSO;
}

/* Casilla visual: durante el arrastre, los seleccionados van con el desplazamiento del ratón. */
static void cel_visual(int i, int *c, int *f)
{
    *c = ic_c[i]; *f = ic_f[i];
    if (arr_estado == 2 && sel[i]) { *c += arr_dc; *f += arr_df; }
}

void area_icone_retangulo(int i, int *x, int *y, int *l, int *a)
{
    int c, f;
    cel_visual(i, &c, &f);
    cel_rect(c, f, x, y);
    *l = ICONE_L; *a = ICONE_A;
}

static void casillas_padrao(void)
{
    int n = icones_por_coluna();
    for (int i = 0; i < N_ICONES; i++) {
        ic_c[i] = id_c[i] = i / n;
        ic_f[i] = id_f[i] = i % n;
    }
}

/* ¿Hay otro icono visible en la casilla? Devuelve su índice o -1. */
static int ocupante(int c, int f, int exceto)
{
    for (int i = 0; i < N_ICONES; i++)
        if (i != exceto && icone_visivel(i) && ic_c[i] == c && ic_f[i] == f) return i;
    return -1;
}

/* La casilla libre más cercana a (c, f); con empate, la primera por columnas. */
static bool livre_perto(int c, int f, int exceto, int *oc, int *of)
{
    int melhor = -1, mc = 0, mf = 0;
    for (int cc = 0; cc < colunas(); cc++)
        for (int ff = 0; ff < icones_por_coluna(); ff++) {
            if (ocupante(cc, ff, exceto) >= 0) continue;
            int d = (cc - c) * (cc - c) * 4 + (ff - f) * (ff - f);
            if (melhor < 0 || d < melhor) { melhor = d; mc = cc; mf = ff; }
        }
    if (melhor < 0) return false;
    *oc = mc; *of = mf;
    return true;
}

static int minuscula(int ch) { return ch >= 'A' && ch <= 'Z' ? ch + 32 : ch; }

/* D313: el rótulo del pendrive es el del volumen; solo el «Pendrive» por defecto se traduce. */
static const char *nome_do_icone(int i)
{
    if (i == ICONE_PENDRIVE) return txt_compara(nome_pendrive, "Pendrive") == 0 ? _("Pendrive") : nome_pendrive;
    if (i >= ICONE_ATAJO0) return icones[i].nome;   /* D540: el nombre del acceso directo ya viene traducido */
    return _(icones[i].nome);
}

static int compara_nomes(int a, int b)
{
    const unsigned char *x = (const unsigned char *)nome_do_icone(a), *y = (const unsigned char *)nome_do_icone(b);
    while (*x && minuscula(*x) == minuscula(*y)) { x++; y++; }
    return minuscula(*x) - minuscula(*y);
}

static uint32_t data_do_icone(int i)
{
    return vfs_data_modificacao(icones[i].programa);   /* D379: también con la raíz en disco */
}

/* ¿a va antes que b según el criterio? */
static bool antes(int a, int b, int crit)
{
    if (crit == ORD_TIPO && icones[a].tipo != icones[b].tipo) return icones[a].tipo < icones[b].tipo;
    if (crit == ORD_FECHA) {
        uint32_t da = data_do_icone(a), db = data_do_icone(b);
        if (da != db) return da > db;   /* lo más reciente primero */
    }
    return compara_nomes(a, b) < 0;
}

/* Reparte los iconos visibles, en el orden dado, por las casillas columna a columna. */
static void repartir(const int *ordem, int n)
{
    int linhas = icones_por_coluna();
    for (int k = 0; k < n; k++) {
        ic_c[ordem[k]] = k / linhas;
        ic_f[ordem[k]] = k % linhas;
    }
}

static int visiveis(int *v)
{
    int n = 0;
    for (int i = 0; i < N_ICONES; i++) if (icone_visivel(i)) v[n++] = i;
    return n;
}

static void fixar_casillas(void)
{
    for (int i = 0; i < N_ICONES; i++) { id_c[i] = ic_c[i]; id_f[i] = ic_f[i]; }
}

/* Ordena por el criterio (ORD_NOMBRE, ORD_TIPO, ORD_FECHA). */
static void ordenar(int crit)
{
    int v[N_ICONES], n = visiveis(v);
    for (int i = 1; i < n; i++) {
        int x = v[i], j = i - 1;
        while (j >= 0 && antes(x, v[j], crit)) { v[j + 1] = v[j]; j--; }
        v[j + 1] = x;
    }
    repartir(v, n);
    criterio = crit;
    manual = true;
    fixar_casillas();
}

/* «Alinear a la rejilla»: quita los huecos, conservando el orden actual (columna a columna). */
static void compactar(bool pelo_pedido)
{
    int v[N_ICONES], n = visiveis(v);
    for (int i = 1; i < n; i++) {
        int x = v[i], j = i - 1;
        int kx = pelo_pedido ? id_c[x] * 1000 + id_f[x] : ic_c[x] * 1000 + ic_f[x];
        while (j >= 0 && (pelo_pedido ? id_c[v[j]] * 1000 + id_f[v[j]] : ic_c[v[j]] * 1000 + ic_f[v[j]]) > kx) {
            v[j + 1] = v[j]; j--;
        }
        v[j + 1] = x;
    }
    repartir(v, n);
}

/* Tras cargar o cambiar la resolución: las casillas pedidas si caben todas, y si no, recolocadas. */
static void ajustar_casillas(void)
{
    if (!manual) { casillas_padrao(); return; }
    if (automatica && criterio != ORD_MANUAL) { int c = criterio; ordenar(c); return; }
    bool cabe = true;
    for (int i = 0; i < N_ICONES && cabe; i++) {
        if (!icone_visivel(i)) continue;
        if (!cel_valida(id_c[i], id_f[i])) { cabe = false; break; }
        for (int j = 0; j < i; j++)
            if (icone_visivel(j) && id_c[j] == id_c[i] && id_f[j] == id_f[i]) cabe = false;
    }
    if (cabe) {
        for (int i = 0; i < N_ICONES; i++) { ic_c[i] = id_c[i]; ic_f[i] = id_f[i]; }
    } else {
        compactar(true);
    }
}

static void registrar_casillas(const char *motivo)
{
    char t[320];
    int n = snformatar(t, sizeof t, "[ICONOS] %s:", motivo);
    for (int i = 0; i < N_ICONES; i++) {
        if (!icone_visivel(i) || n + 24 >= (int)sizeof t) continue;
        n += snformatar(t + n, sizeof t - (size_t)n, " %s=%d,%d", icones[i].chave, ic_c[i], ic_f[i]);
    }
    klog("%s\n", t);
}

/* ---- Persistencia: /home/.config/escritorio.conf ----
 *   orden=manual|nombre|tipo|fecha
 *   auto=si|no
 *   <clave>=<columna>,<fila>        (una línea por icono) */
static void pasta_de_arquivo(const char *c, char *pasta)
{
    txt_copia_n(pasta, c, CAMINHO_MAX);
    char *u = NULL;
    for (char *p = pasta; *p; p++) if (*p == '/') u = p;
    if (u && u != pasta) *u = 0;
}

int escrever_atomico(const char *dest, const char *tmp, const void *dados, uint32_t n)
{
    const char *rd, *rt;
    montagem_t *m = montagem_de(dest, &rd);
    if (m) {
        if (m->opcoes & MONTAR_SO_LEITURA) return ERRO_SO_LEITURA;
        if (!montagem_de(tmp, &rt)) return ERRO_ACESSO;
        const char *rp;
        char pasta[CAMINHO_MAX];
        pasta_de_arquivo(dest, pasta);
        if (montagem_de(pasta, &rp) == m && *rp) m->fs->criar_pasta(m->priv, rp);
        arq_montado_t *a = kcalloc(sizeof(arq_montado_t) + m->fs->tam_arq);
        if (!a) return ERRO_SEM_MEMORIA;
        uint32_t tam = 0;
        int r = m->fs->abrir(m->priv, rt, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR, a->dados, &tam);
        if (r >= 0) {
            r = m->fs->escrever(m->priv, a->dados, 0, dados, n, &tam);
            if (r >= 0 && m->fs->sincronizar) m->fs->sincronizar(m->priv, a->dados);
            m->fs->fechar(m->priv, a->dados);
            if (r >= 0) r = m->fs->renomear(m->priv, rt, rd);
        }
        kfree(a);
        return r;
    }
    {
        char pasta[CAMINHO_MAX];
        pasta_de_arquivo(dest, pasta);
        if (!vfs_achar(pasta)) vfs_criar(pasta, TIPO_PASTA, NULL);
    }
    no_t *x = vfs_achar(tmp);
    if (x) vfs_truncar(x);
    else {
        int r = vfs_criar(tmp, TIPO_ARQUIVO, &x);
        if (r < 0) return r;
    }
    int r = vfs_escrever(x, 0, dados, n);
    if (r < 0) return r;
    return vfs_renomear(tmp, dest);
}

static void guardar_conf(void)
{
    static const char *const nomes_ord[] = { "manual", "nombre", "tipo", "fecha" };
    char t[640];
    int n = snformatar(t, sizeof t, "# Escritorio de SaguiOS (D268): orden, organización automática y casilla de cada icono\n"
                       "orden=%s\nauto=%s\n", nomes_ord[criterio], automatica ? "si" : "no");
    for (int i = 0; i < N_ICONES; i++)
        n += snformatar(t + n, sizeof t - (size_t)n, "%s=%d,%d\n", icones[i].chave, id_c[i], id_f[i]);
    int r = escrever_atomico(CONF_ESCRITORIO, CONF_NOVO, t, (uint32_t)n);
    if (r >= 0 && permisos_sessao_casa()[0])   /* D340: el archivo es de la cuenta, no de root */
        vfs_fixar_meta(CONF_ESCRITORIO, (int32_t)permisos_uid_inicial(), (int32_t)permisos_sessao_gid(), -1);
    klog("[ICONOS] guardado en %s (%d bytes): %d\n", CONF_ESCRITORIO, n, r);
}

static bool le_inteiro(const char **p, const char *fim, int *v)
{
    int n = 0;
    bool algum = false;
    while (*p < fim && **p >= '0' && **p <= '9') { n = n * 10 + (**p - '0'); (*p)++; algum = true; if (n > 100000) return false; }
    *v = n;
    return algum;
}

/* D540: los accesos directos de la cuenta (inicio.conf) a los huecos del final de la tabla. */
void area_atajos_sincronizar(void)
{
    idatos_cargar();
    for (int k = 0; k < N_ATAJOS; k++) atajo_on[k] = false;
    for (int k = 0; k < idatos_natajos() && k < N_ATAJOS; k++) {
        const char *e = idatos_atajo(k), *bar = e;
        for (const char *q = e; *q; q++) if (*q == '|') bar = q;
        if (*bar != '|') continue;
        size_t n = (size_t)(bar - e);
        if (n >= sizeof atajo_nome[0]) n = sizeof atajo_nome[0] - 1;
        txt_copia_n(atajo_nome[k], e, n + 1); atajo_nome[k][n] = 0;
        txt_copia_n(atajo_prog[k], bar + 1, sizeof atajo_prog[0]);
        const desenho_t *ic = barra_icono_de_programa(atajo_prog[k]);
        icones[ICONE_ATAJO0 + k].desenho = ic ? ic : &arte_inicio;
        atajo_on[k] = true;
    }
}

bool area_atajo_existe(const char *caminho)
{
    for (int k = 0; k < N_ATAJOS; k++) if (atajo_on[k] && txt_compara(atajo_prog[k], caminho) == 0) return true;
    return false;
}

/* Lee el archivo. Las claves que ya no existen se ignoran; los iconos nuevos (o repetidos) van a la
 * primera casilla libre. */
static void carregar_conf(void)
{
    uint8_t *d;
    uint32_t tam;
    if (!vfs_existe_arquivo(CONF_ESCRITORIO) || vfs_ler_inteiro(CONF_ESCRITORIO, &d, &tam) < 0) return;
    bool tem[N_ICONES];
    for (int i = 0; i < N_ICONES; i++) tem[i] = false;
    casillas_padrao();
    int lidos = 0;
    const char *p = (const char *)d, *fim = p + tam;
    while (p < fim) {
        const char *l = p, *le = p;
        while (le < fim && *le != '\n') le++;
        p = le < fim ? le + 1 : le;
        if (le > l && le[-1] == '\r') le--;
        if (l >= le || *l == '#') continue;
        const char *eq = l;
        while (eq < le && *eq != '=') eq++;
        if (eq >= le) continue;
        size_t kl = (size_t)(eq - l);
        const char *v = eq + 1;
        if (kl == 5 && txt_compara_n(l, "orden", 5) == 0) {
            if (txt_comeca_com(v, "nombre")) criterio = ORD_NOMBRE;
            else if (txt_comeca_com(v, "tipo")) criterio = ORD_TIPO;
            else if (txt_comeca_com(v, "fecha")) criterio = ORD_FECHA;
            else criterio = ORD_MANUAL;
            continue;
        }
        if (kl == 4 && txt_compara_n(l, "auto", 4) == 0) { automatica = v < le && *v == 's'; continue; }
        for (int i = 0; i < N_ICONES; i++) {
            if (txt_tamanho(icones[i].chave) != kl || txt_compara_n(l, icones[i].chave, kl) != 0) continue;
            int c, f;
            const char *q = v;
            if (!le_inteiro(&q, le, &c) || q >= le || *q != ',') break;
            q++;
            if (!le_inteiro(&q, le, &f)) break;
            bool repetida = false;
            for (int j = 0; j < N_ICONES; j++)
                if (j != i && tem[j] && id_c[j] == c && id_f[j] == f) repetida = true;
            if (repetida || tem[i]) break;
            id_c[i] = c; id_f[i] = f;
            tem[i] = true;
            lidos++;
            break;
        }
    }
    kfree(d);
    /* Los que no estaban en el archivo (iconos nuevos): la primera casilla libre, por columnas. */
    for (int i = 0; i < N_ICONES; i++) {
        if (tem[i]) continue;
        bool achou = false;
        for (int c = 0; c < colunas() + 4 && !achou; c++)
            for (int f = 0; f < icones_por_coluna() && !achou; f++) {
                bool uso = false;
                for (int j = 0; j < N_ICONES; j++)
                    if (j != i && (tem[j] || j < i) && id_c[j] == c && id_f[j] == f) uso = true;
                if (!uso) { id_c[i] = c; id_f[i] = f; achou = true; }
            }
        tem[i] = true;
    }
    manual = true;
    klog("[ICONOS] cargado %s: %d casillas, orden %d, automatica %d\n", CONF_ESCRITORIO, lidos, criterio, automatica);
}

/* Interpolación de un canal en enteros. */
static uint32_t mistura(uint32_t a, uint32_t b, int num, int den)
{
    uint32_t r = 0;
    for (int s = 0; s <= 16; s += 8) {
        int ca = (int)((a >> s) & 255), cb = (int)((b >> s) & 255);
        r |= (uint32_t)(ca + (cb - ca) * num / den) << s;
    }
    return r;
}

static void texto_com_sombra(superficie_t *s, int x, int y, const char *t, uint32_t cor)
{
    /* La sombra es oscura bajo texto claro y clara bajo texto oscuro (D428: escritorios de arena, blancos...). */
    sup_texto(s, x + 1, y + 1, t, esq_lum(cor) > 128 ? 0x101010 : 0xF0F0F0);
    sup_texto(s, x, y, t, cor);
}

/* Aclara los píxeles de un rectángulo (selección de iconos y rectángulo de selección). */
static void realcar(superficie_t *s, int x, int y, int l, int a, int pct)
{
    int x0 = x < s->cx0 ? s->cx0 : x, y0 = y < s->cy0 ? s->cy0 : y;
    int x1 = x + l > s->cx1 ? s->cx1 : x + l, y1 = y + a > s->cy1 ? s->cy1 : y + a;
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++)
            s->px[j * s->larg + i] = mistura(s->px[j * s->larg + i], 0xFFFFFF, pct, 100);
}

/* D380: el logo «IA Powered», abajo a la izquierda (la barra de tareas va arriba y la mascota
 * abajo a la derecha), como una marca de agua: el chip de arte.c a escala 2 y el texto, mezclados
 * con el fondo. Si un icono ocupa ese sitio, se corre a la derecha hasta un hueco libre. */
static bool marca_ia;
static int marca_vx = -1, marca_vy;   /* donde se dibujó la última vez (para repintar al mover iconos) */
static void desenhar_fundo_em(int rx, int ry, int rl, int ra);
#define MARCA_L 124
#define MARCA_A 32
static void marca_ia_rect(int *x, int *y)
{
    int pl, pa;
    prim_tam(&pl, &pa);
    *y = pa - MARCA_A - 12;
    *x = 10;
    for (int tent = 0; tent < 8; tent++) {
        bool livre = true;
        for (int i = 0; i < QTD_ICONES && livre; i++) {
            if (!icone_visivel(i)) continue;
            int ix, iy, il, ia;
            area_icone_retangulo(i, &ix, &iy, &il, &ia);
            if (ix < *x + MARCA_L && *x < ix + il && iy < *y + MARCA_A && *y < iy + ia) { livre = false; *x = ix + il + 6; }
        }
        if (livre) return;
    }
}

/* D418: en las imagenes de depuracion (bit CAB_USU_DEPURACION de la cabecera, que solo pone
 * «make debug_variantes») un aviso en rojo abajo a la izquierda, sobre el fondo y debajo de las ventanas:
 * deja claro que es una imagen de prueba con acceso SSH para revision automatica. */
static void desenhar_aviso_depuracao(superficie_t *s)
{
    if (!(cabecalho_boot[CAB_USU_OPC] & CAB_USU_DEPURACAO)) return;
    const char *l1 = "IMAGEN DE PRUEBA", *l2 = "Acceso SSH para revision automatica";
    int pl, pa;
    prim_tam(&pl, &pa);
    int w = texto_largura(l2) + 20, h = 40;
    int x = 10, y = pa - h - 12 - (marca_ia ? MARCA_A + 8 : 0);   /* abajo a la izquierda (encima del logo IA si lo hay) */
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int px = x + i, py = y + j;
            if (px < s->cx0 || px >= s->cx1 || py < s->cy0 || py >= s->cy1) continue;
            uint32_t *p = &s->px[py * s->larg + px];
            *p = (i < 2 || j < 2 || i >= w - 2 || j >= h - 2) ? 0xE02020 : mistura(*p, 0x000000, 65, 100);
        }
    sup_texto(s, x + 10, y + 6, l1, 0xFF5050);
    sup_texto(s, x + 10, y + 22, l2, 0xFF5050);
}

static void desenhar_marca_ia(superficie_t *s)
{
    if (!marca_ia) return;
    int x, y;
    marca_ia_rect(&x, &y);
    marca_vx = x; marca_vy = y;
    for (int j = 0; j < arte_marca_ia.altura; j++)
        for (int i = 0; i < arte_marca_ia.largura; i++) {
            uint32_t cor;
            if (!arte_cor(arte_marca_ia.linhas[j][i], &cor)) continue;
            for (int dy = 0; dy < 2; dy++)
                for (int dx = 0; dx < 2; dx++) {
                    int px = x + i * 2 + dx, py = y + j * 2 + dy;
                    if (px < s->cx0 || px >= s->cx1 || py < s->cy0 || py >= s->cy1) continue;
                    uint32_t *p = &s->px[py * s->larg + px];
                    *p = mistura(*p, cor, 70, 100);
                }
        }
    texto_com_sombra(s, x + 38, y + 1, "IA", 0xFFFFFF);
    texto_com_sombra(s, x + 38, y + 16, "Powered", 0xF0F0E0);
}

void area_marca_ia(bool ativa)
{
    if (ativa == marca_ia || !fundo) { marca_ia = ativa; return; }
    int x, y;
    marca_ia_rect(&x, &y);
    marca_ia = ativa;
    desenhar_fundo_em(x - 2, y - 2, MARCA_L + 4, MARCA_A + 4);
    gui_redesenhar(x - 2, y - 2, MARCA_L + 4, MARCA_A + 4);
    gui_mostrar();
}

/* Redibuja en la superficie del fondo solo el rectángulo dado (D268: así mover un icono no
 * repinta todo el escritorio). Con la imagen elegida se copian solo esas líneas. */
static uint32_t fundo_versao;   /* D662: sube en cada repintado del fondo (el cristal desenfoca lo que hay en él) */

static void desenhar_fundo_em(int rx, int ry, int rl, int ra)
{
    fundo_versao++;
    superficie_t s;
    sup_iniciar(&s, fundo, larg, alt);
    sup_recorte(&s, rx, ry, rl, ra);
    int x0 = s.cx0, y0 = s.cy0, x1 = s.cx1, y1 = s.cy1;
    if (x0 >= x1 || y0 >= y1) return;
    if (base) {   /* imagen elegida en Configuración: ya viene escalada a la pantalla */
        for (int y = y0; y < y1; y++) memcpy(fundo + y * larg + x0, base + y * larg + x0, (uint32_t)(x1 - x0) * 4);
        goto iconos;
    }
    /* Degradado vertical en los colores de Brasil: verde arriba, amarillo en el medio,
     * azul abajo, en tonos más suaves que los de la bandera para que el texto y los
     * íconos sigan siendo legibles. */
    const esquema_t *q = esquema();   /* D428: con «SaguiOS» el tricolor de siempre; los demás, degradado de dos colores */
    const uint32_t verde = 0x0B7A3E, amarelo = 0xE0B92A, azul = 0x14337E;
    for (int y = y0; y < y1; y++) {
        uint32_t c = q->escritorio_liso ? mistura(q->escritorio_a, q->escritorio_b, y, alt > 1 ? alt - 1 : 1)
                   : y < alt / 2 ? mistura(verde, amarelo, y, alt / 2)
                                 : mistura(amarelo, azul, y - alt / 2, alt - alt / 2);
        uint32_t *p = fundo + y * larg;
        for (int x = x0; x < x1; x++) p[x] = c;
    }
    /* La mascota, grande, en la esquina de abajo a la derecha. */
    int pl, pa;
    prim_tam(&pl, &pa);
    int esc = pl >= 1000 ? 5 : 3;
    int mx = pl - 32 * esc - 30, my = pa - 32 * esc - 40;
    sup_desenho(&s, mx, my, &arte_sagui, esc);
    texto_com_sombra(&s, mx + 16 * esc - texto_largura(SAGUI_NOME) / 2, my + 32 * esc + 6, SAGUI_NOME, q->escritorio_texto);
iconos:
    desenhar_marca_ia(&s);   /* D380: debajo de los iconos */
    desenhar_aviso_depuracao(&s);   /* D418 */
    /* Íconos con el nombre abajo, cada uno en su casilla. */
    for (int i = 0; i < QTD_ICONES; i++) {
        if (!icone_visivel(i)) continue;
        int x, y, l, a;
        area_icone_retangulo(i, &x, &y, &l, &a);
        if (x + l <= x0 || x >= x1 || y + a <= y0 || y >= y1) continue;
        if (sel[i]) realcar(&s, x + 2, y - 2, l - 4, ICONE_A - 2, 28);
        sup_desenho(&s, x + (l - 64) / 2, y, icones[i].desenho, 2);
        const char *nome = nome_do_icone(i);
        texto_com_sombra(&s, x + (l - texto_largura(nome)) / 2, y + 68, nome, esquema()->escritorio_texto);
        if (foco_esc && foco_ic == i) sup_moldura(&s, x + 2, y - 2, l - 4, ICONE_A - 2, 0xFFFFFF);
    }
    if (banda_vis) {   /* rectángulo de selección */
        int bx = banda_x0 < banda_x1 ? banda_x0 : banda_x1, by = banda_y0 < banda_y1 ? banda_y0 : banda_y1;
        int bl = (banda_x0 < banda_x1 ? banda_x1 - banda_x0 : banda_x0 - banda_x1) + 1;
        int ba = (banda_y0 < banda_y1 ? banda_y1 - banda_y0 : banda_y0 - banda_y1) + 1;
        realcar(&s, bx, by, bl, ba, 18);
        sup_moldura(&s, bx, by, bl, ba, 0xFFFFFF);
    }
}

static void desenhar_fundo(void) { desenhar_fundo_em(0, 0, larg, alt); }

/* Rectángulo sucio acumulado de un cambio de iconos: se repinta el fondo ahí y se avisa al gestor. */
static int suja_x0, suja_y0, suja_x1, suja_y1;
static void suja_limpar(void) { suja_x0 = suja_y0 = 100000; suja_x1 = suja_y1 = -100000; }
static void suja_rect(int x, int y, int l, int a)
{
    if (x < suja_x0) suja_x0 = x;
    if (y < suja_y0) suja_y0 = y;
    if (x + l > suja_x1) suja_x1 = x + l;
    if (y + a > suja_y1) suja_y1 = y + a;
}
static void suja_icone(int i)
{
    int x, y, l, a;
    area_icone_retangulo(i, &x, &y, &l, &a);
    suja_rect(x - 2, y - 4, l + 4, a + 6);
}
static void suja_todos(void) { for (int i = 0; i < N_ICONES; i++) if (icone_visivel(i)) suja_icone(i); }
static void suja_aplicar(void)
{
    if (suja_x0 >= suja_x1) return;
    if (marca_ia) {   /* D380: el logo se aparta de los iconos: se repinta donde estaba y donde va */
        int x, y;
        marca_ia_rect(&x, &y);
        if (marca_vx >= 0 && (x != marca_vx || y != marca_vy)) {
            suja_rect(marca_vx - 2, marca_vy - 2, MARCA_L + 4, MARCA_A + 4);
            suja_rect(x - 2, y - 2, MARCA_L + 4, MARCA_A + 4);
        }
    }
    desenhar_fundo_em(suja_x0, suja_y0, suja_x1 - suja_x0, suja_y1 - suja_y0);
    gui_redesenhar(suja_x0, suja_y0, suja_x1 - suja_x0, suja_y1 - suja_y0);
    suja_limpar();
}

bool area_iniciar(void)
{
    larg = (int)video_largura();
    alt = (int)video_altura();
    fundo = kmalloc((uint32_t)(larg * alt) * 4);
    if (!fundo) return false;
    {   /* D318: «Instalar SaguiOS» en el escritorio del modo en vivo (pendrive o CD) */
        disco_t *d = disco_arranque_real();
        /* D617: nunca en un disco instalado (su cabecera lleva el identificador de la instalación, «SGIN», D179) */
        bool instalado = cabecalho_boot[144] == 'S' && cabecalho_boot[145] == 'G' && cabecalho_boot[146] == 'I' && cabecalho_boot[147] == 'N';
        instalar_visivel = d && !instalado && (d->removivel || d->imagem_cd || d->cd);
    }
    suja_limpar();
    area_atajos_sincronizar();
    carregar_conf();
    ajustar_casillas();
    registrar_casillas("casillas al arrancar");
    desenhar_fundo();
    return true;
}

/* El modo de video cambió (D059): fondo nuevo del tamaño de la pantalla. */
bool area_tela_mudou(void)
{
    int l = (int)video_largura(), a = (int)video_altura();
    uint32_t *novo = kmalloc((uint32_t)(l * a) * 4);
    if (!novo) return false;
    kfree(fundo);
    fundo = novo;
    if (base) {   /* se reescala (vecino más próximo); el próximo arranque la ajusta bien */
        uint32_t *nb = kmalloc((uint32_t)(l * a) * 4);
        if (nb) {
            for (int y = 0; y < a; y++) {
                const uint32_t *o = base + (y * alt / a) * larg;
                for (int x = 0; x < l; x++) nb[y * l + x] = o[x * larg / l];
            }
        }
        kfree(base);
        base = nb;
    }
    larg = l; alt = a;
    arr_estado = 0; banda_vis = false;
    ajustar_casillas();
    registrar_casillas("casillas tras cambiar de resolucion");
    desenhar_fundo();
    return true;
}

/* Fondo personalizado (D112, SIS_FUNDO): la imagen llega ya escalada, por tandas de líneas. */
bool area_fundo_personalizado(void) { return base != NULL; }

void area_fundo_padrao(void)
{
    if (!base) return;
    kfree(base);
    base = NULL;
    desenhar_fundo();
}

int area_fundo_linhas(const uint32_t *px, int y, int n)
{
    if (y < 0 || n <= 0 || y + n > alt) return ERRO_INVALIDO;
    if (!base) {
        base = kmalloc((uint32_t)(larg * alt) * 4);
        if (!base) return ERRO_SEM_MEMORIA;
        memset(base, 0, (uint32_t)(larg * alt) * 4);
    }
    memcpy(base + y * larg, px, (uint32_t)(n * larg) * 4);
    return 0;
}

void area_fundo_fim(void)
{
    desenhar_fundo();
    gui_redesenhar(0, 0, larg, alt);
    gui_mostrar();
}

/* D340: empieza otra sesión (o se cerró una): las casillas de los iconos son las de su carpeta. */
void area_sessao_nova(void)
{
    gui_widgets_sessao_nova();   /* D365: los widgets de la sesión anterior terminan */
    permisos_sessao_caminho(conf_escritorio, sizeof conf_escritorio, "/.config/escritorio.conf");
    permisos_sessao_caminho(conf_novo, sizeof conf_novo, "/.config/escritorio.conf.nuevo");
    criterio = ORD_MANUAL;
    automatica = false;
    manual = false;
    casillas_padrao();
    area_atajos_sincronizar();
    carregar_conf();
    ajustar_casillas();
    registrar_casillas("casillas de la sesion");
    if (fundo) desenhar_fundo();
}

/* D313: cambió el idioma: los rótulos de los iconos van pintados en el fondo, se pintan de nuevo. */
/* D428: cambió el esquema de apariencia: el fondo y las etiquetas de los iconos se pintan de nuevo. */
void area_tema_mudou(void)
{
    if (fundo) desenhar_fundo();
}

void area_idioma_mudou(void)
{
    if (fundo) desenhar_fundo();
}

void area_fundo(superficie_t *s)
{
    sup_copiar(s, 0, 0, fundo, larg, alt, larg);
}

/* D662: el fondo ya compuesto, para el cristal, y su versión. */
const uint32_t *area_fundo_px(int *l, int *a)
{
    *l = larg; *a = alt;
    return fundo;
}
uint32_t area_fundo_versao(void) { return fundo_versao; }

int area_icone_em(int x, int y)
{
    for (int i = 0; i < QTD_ICONES; i++) {
        if (!icone_visivel(i)) continue;
        int ix, iy, l, a;
        area_icone_retangulo(i, &ix, &iy, &l, &a);
        if (x >= ix && x < ix + l && y >= iy && y < iy + a) return i;
    }
    return -1;
}

/* ---- Ratón y teclado sobre los iconos (D268) ---- */
static void mudar_foco(int i)
{
    if (foco_ic >= 0 && icone_visivel(foco_ic)) suja_icone(foco_ic);
    foco_ic = i;
    if (i >= 0) suja_icone(i);
}

static void desmarcar_todos(void)
{
    for (int i = 0; i < N_ICONES; i++)
        if (sel[i]) { sel[i] = false; if (icone_visivel(i)) suja_icone(i); }
}

static void selecionar_so(int i)
{
    desmarcar_todos();
    sel[i] = true;
    suja_icone(i);
}

/* Botón izquierdo pulsado en el escritorio: ic = icono bajo el ratón o -1. */
void area_icone_clique(int ic, int x, int y, bool ctrl)
{
    suja_limpar();
    foco_esc = true;
    arr_ctrl = ctrl;
    arr_sozinho = false;
    if (ic >= 0) {
        mudar_foco(ic);
        if (ctrl) {
            sel[ic] = !sel[ic];
            suja_icone(ic);
        } else if (!sel[ic]) {
            selecionar_so(ic);
        } else {
            int n = 0;
            for (int i = 0; i < N_ICONES; i++) if (sel[i]) n++;
            arr_sozinho = n > 1;
        }
        arr_estado = sel[ic] ? 1 : 0;
        arr_ic = ic;
    } else {
        mudar_foco(-1);
        if (!ctrl) desmarcar_todos();
        for (int i = 0; i < N_ICONES; i++) sel_base[i] = sel[i];
        arr_estado = 3;
        banda_vis = false;
        banda_x0 = banda_x1 = x; banda_y0 = banda_y1 = y;
    }
    arr_x0 = x; arr_y0 = y;
    arr_dc = arr_df = 0;
    suja_aplicar();
}

static int celulas_de(int v, int passo)
{
    return v >= 0 ? (v + passo / 2) / passo : -((-v + passo / 2) / passo);
}

/* Suelta los iconos seleccionados en las casillas del arrastre. Uno solo que cae encima de otro se
 * intercambia con él; un grupo desplaza a los ocupantes a la casilla libre más cercana. */
static void soltar_icones(void)
{
    int dc = arr_dc, df = arr_df;
    suja_limpar();
    for (int i = 0; i < N_ICONES; i++) if (sel[i] && icone_visivel(i)) suja_icone(i);   /* donde se ven ahora */
    arr_estado = 0;
    arr_dc = arr_df = 0;
    if (dc == 0 && df == 0) { suja_aplicar(); return; }
    int nsel = 0, unico = -1, oc[N_ICONES], of[N_ICONES];
    for (int i = 0; i < N_ICONES; i++) {
        oc[i] = ic_c[i]; of[i] = ic_f[i];
        if (sel[i] && icone_visivel(i)) { nsel++; unico = i; }
    }
    for (int i = 0; i < N_ICONES; i++)
        if (sel[i] && icone_visivel(i)) { ic_c[i] += dc; ic_f[i] += df; }
    bool movido[N_ICONES];
    int pendentes[N_ICONES], np = 0;
    for (int j = 0; j < N_ICONES; j++) {
        movido[j] = sel[j] && icone_visivel(j);
        if (movido[j] || !icone_visivel(j)) continue;
        bool choca = false;
        for (int i = 0; i < N_ICONES; i++)
            if (sel[i] && icone_visivel(i) && ic_c[i] == ic_c[j] && ic_f[i] == ic_f[j]) choca = true;
        if (!choca) continue;
        if (nsel == 1) { ic_c[j] = oc[unico]; ic_f[j] = of[unico]; movido[j] = true; }
        else pendentes[np++] = j;
    }
    for (int k = 0; k < np; k++) {
        int j = pendentes[k], c, f;
        if (livre_perto(ic_c[j], ic_f[j], j, &c, &f)) {
            /* livre_perto ve las casillas de los demás ya colocados; la de j sigue ocupada por un seleccionado */
            ic_c[j] = c; ic_f[j] = f;
        }
        movido[j] = true;
    }
    manual = true;
    criterio = ORD_MANUAL;
    for (int i = 0; i < N_ICONES; i++) if (movido[i] && icone_visivel(i)) suja_icone(i);
    if (automatica) { ordenar(ORD_NOMBRE); suja_todos(); }
    fixar_casillas();
    if (nsel == 1) klog("[ICONOS] arrastre: %s -> %d,%d\n", icones[unico].chave, ic_c[unico], ic_f[unico]);
    else klog("[ICONOS] arrastre de %d iconos (%+d,%+d casillas)\n", nsel, dc, df);
    registrar_casillas("casillas");
    guardar_conf();
    suja_aplicar();
}

/* Movimiento y soltado del botón con un arrastre en marcha. Devuelve true si el evento ya es suyo. */
bool area_icone_arrasto(int x, int y, uint8_t botoes)
{
    if (!arr_estado) return false;
    bool largou = !(botoes & BOTAO_ESQUERDO);
    int dx = x - arr_x0, dy = y - arr_y0;
    bool longe = dx >= 4 || dx <= -4 || dy >= 4 || dy <= -4;
    suja_limpar();
    if (arr_estado == 1) {
        if (largou) {
            if (arr_sozinho && !arr_ctrl) { selecionar_so(arr_ic); suja_aplicar(); }
            arr_estado = 0;
            return true;
        }
        if (longe) arr_estado = 2;
    }
    if (arr_estado == 2) {
        if (largou) { soltar_icones(); return true; }
        int minc = 1000, maxc = -1, minf = 1000, maxf = -1;
        for (int i = 0; i < N_ICONES; i++) {
            if (!sel[i] || !icone_visivel(i)) continue;
            if (ic_c[i] < minc) minc = ic_c[i];
            if (ic_c[i] > maxc) maxc = ic_c[i];
            if (ic_f[i] < minf) minf = ic_f[i];
            if (ic_f[i] > maxf) maxf = ic_f[i];
        }
        int dc = celulas_de(dx, CEL_L), df = celulas_de(dy, ICONE_PASSO);
        if (dc < -minc) dc = -minc;
        if (dc > colunas() - 1 - maxc) dc = colunas() - 1 - maxc;
        if (df < -minf) df = -minf;
        if (df > icones_por_coluna() - 1 - maxf) df = icones_por_coluna() - 1 - maxf;
        if (dc != arr_dc || df != arr_df) {
            for (int i = 0; i < N_ICONES; i++) if (sel[i] && icone_visivel(i)) suja_icone(i);
            arr_dc = dc; arr_df = df;
            for (int i = 0; i < N_ICONES; i++) if (sel[i] && icone_visivel(i)) suja_icone(i);
            suja_aplicar();
        }
        return true;
    }
    /* arr_estado == 3: rectángulo de selección */
    if (banda_vis) {
        int bx = banda_x0 < banda_x1 ? banda_x0 : banda_x1, by = banda_y0 < banda_y1 ? banda_y0 : banda_y1;
        suja_rect(bx - 1, by - 1, (banda_x0 < banda_x1 ? banda_x1 - banda_x0 : banda_x0 - banda_x1) + 3,
                  (banda_y0 < banda_y1 ? banda_y1 - banda_y0 : banda_y0 - banda_y1) + 3);
    }
    if (largou) {
        banda_vis = false;
        suja_aplicar();
        int n = 0;
        for (int i = 0; i < N_ICONES; i++) if (sel[i] && icone_visivel(i)) n++;
        klog("[ICONOS] seleccion por rectangulo: %d iconos\n", n);
        arr_estado = 0;
        return true;
    }
    if (!banda_vis && longe) banda_vis = true;
    if (banda_vis) {
        banda_x1 = x < 0 ? 0 : (x >= larg ? larg - 1 : x);
        banda_y1 = y < 0 ? 0 : (y >= alt ? alt - 1 : y);
        int bx = banda_x0 < banda_x1 ? banda_x0 : banda_x1, by = banda_y0 < banda_y1 ? banda_y0 : banda_y1;
        int bl = (banda_x0 < banda_x1 ? banda_x1 - banda_x0 : banda_x0 - banda_x1) + 1;
        int ba = (banda_y0 < banda_y1 ? banda_y1 - banda_y0 : banda_y0 - banda_y1) + 1;
        suja_rect(bx - 1, by - 1, bl + 2, ba + 2);
        for (int i = 0; i < N_ICONES; i++) {
            if (!icone_visivel(i)) continue;
            int ix, iy, il, ia;
            area_icone_retangulo(i, &ix, &iy, &il, &ia);
            bool dentro = ix < bx + bl && ix + il > bx && iy < by + ba && iy + ia > by;
            bool nuevo = arr_ctrl ? (sel_base[i] != dentro) : dentro;   /* con Ctrl el rectángulo invierte */
            if (nuevo != sel[i]) { sel[i] = nuevo; suja_icone(i); }
        }
        suja_aplicar();
    }
    return true;
}

/* El teclado deja de ser del escritorio (otra ventana tomó el foco). */
void area_foco_perder(void)
{
    if (!foco_esc) return;
    foco_esc = false;
    suja_limpar();
    if (foco_ic >= 0 && icone_visivel(foco_ic)) suja_icone(foco_ic);
    suja_aplicar();
}

static void navegar(int dir)
{
    suja_limpar();
    int cur = foco_ic >= 0 && icone_visivel(foco_ic) ? foco_ic : -1, melhor = -1, custo = 0;
    if (cur < 0) {   /* sin foco: el primero por columnas */
        for (int i = 0; i < N_ICONES; i++) {
            if (!icone_visivel(i)) continue;
            if (melhor < 0 || ic_c[i] * 1000 + ic_f[i] < ic_c[melhor] * 1000 + ic_f[melhor]) melhor = i;
        }
    } else {
        for (int j = 0; j < N_ICONES; j++) {
            if (j == cur || !icone_visivel(j)) continue;
            int dc = ic_c[j] - ic_c[cur], df = ic_f[j] - ic_f[cur], prim, perp;
            if (dir == TECLA_DIREITA) { prim = dc; perp = df; }
            else if (dir == TECLA_ESQUERDA) { prim = -dc; perp = df; }
            else if (dir == TECLA_BAIXO) { prim = df; perp = dc; }
            else { prim = -df; perp = dc; }
            if (prim <= 0) continue;
            int c = prim + 3 * (perp < 0 ? -perp : perp);
            if (melhor < 0 || c < custo) { melhor = j; custo = c; }
        }
    }
    if (melhor >= 0) {
        selecionar_so(melhor);
        mudar_foco(melhor);
        klog("[ICONOS] foco: %s\n", icones[melhor].chave);
    }
    suja_aplicar();
}

/* Tecla con el foco en el escritorio: flechas para moverse, Intro para abrir, Esc para soltar el foco. */
bool area_icone_tecla(int t, uint32_t mods)
{
    if (!foco_esc || (mods & 7)) return false;
    if (t == TECLA_CIMA || t == TECLA_BAIXO || t == TECLA_ESQUERDA || t == TECLA_DIREITA) { navegar(t); return true; }
    if ((t == '\n' || t == '\r') && foco_ic >= 0 && icone_visivel(foco_ic)) { area_icone_abrir(foco_ic); return true; }
    if (t == TECLA_ESC) {
        suja_limpar();
        desmarcar_todos();
        mudar_foco(-1);
        foco_esc = false;
        suja_aplicar();
        return true;
    }
    return false;
}

/* Muestra u oculta el ícono del pendrive (H34). Devuelve true si cambió. */
bool area_pendrive(bool presente, const char *rotulo)
{
    char nome[24];
    txt_copia_n(nome, rotulo && rotulo[0] ? rotulo : "Pendrive", sizeof nome);
    if (presente == pendrive_visivel && txt_compara(nome, nome_pendrive) == 0) return false;
    bool aparece = presente && !pendrive_visivel;
    pendrive_visivel = presente;
    txt_copia_n(nome_pendrive, nome, sizeof nome_pendrive);
    if (aparece && manual) {   /* su casilla pedida si sigue libre; si no, la libre más próxima */
        if (automatica && criterio != ORD_MANUAL) { int c = criterio; ordenar(c); }
        else if (!cel_valida(ic_c[ICONE_PENDRIVE], ic_f[ICONE_PENDRIVE]) ||
                 ocupante(ic_c[ICONE_PENDRIVE], ic_f[ICONE_PENDRIVE], ICONE_PENDRIVE) >= 0) {
            int c, f;
            if (livre_perto(ic_c[ICONE_PENDRIVE], ic_f[ICONE_PENDRIVE], ICONE_PENDRIVE, &c, &f)) {
                ic_c[ICONE_PENDRIVE] = id_c[ICONE_PENDRIVE] = c;
                ic_f[ICONE_PENDRIVE] = id_f[ICONE_PENDRIVE] = f;
            }
        }
    }
    if (!presente && foco_ic == ICONE_PENDRIVE) { foco_ic = -1; foco_esc = false; }
    sel[ICONE_PENDRIVE] = sel[ICONE_PENDRIVE] && presente;
    desenhar_fundo();
    return true;
}

static disco_t *primeiro_disco(void)
{
    for (int i = 0; i < MAX_DISCOS; i++) {
        disco_t *d = disco_indice(i);
        if (d && d->presente && !d->pai && d->removivel && !d->de_boot) return d;
    }
    return NULL;
}

/* "Quitar con seguridad" del pendrive: graba lo que falta y desmonta. */
static void remover_pendrive(void)
{
    disco_t *d = disco_pendrive_montado();
    if (d) disco_desmontar(d);
    else gui_aviso(_("El pendrive no está montado: puedes retirarlo."));
}

/* Respuesta del menú de un ícono (D051): "dado" es el ícono. */
static void resposta_icone(int indice, int janela, int i)
{
    (void)janela;
    if (indice == 0) area_icone_abrir(i);
    else if (indice == 2 && i == ICONE_PENDRIVE) remover_pendrive();
}

/* Botón derecho en un ícono: menú con "Abrir" y, en el pendrive, "Quitar con
 * seguridad" (antes el botón derecho en el pendrive ya desmontaba directo, sin
 * preguntar nada; ahora la persona ve lo que va a pasar). */
void area_icone_direito(int i, int x, int y)
{
    if (i < 0 || i >= QTD_ICONES) return;
    if (!sel[i]) { suja_limpar(); selecionar_so(i); suja_aplicar(); }
    char itens[96];
    if (i == ICONE_PENDRIVE) snformatar(itens, sizeof itens, "%s\n-\n%s", _("Abrir"), _("Quitar con seguridad"));
    else snformatar(itens, sizeof itens, "%s", _("Abrir"));
    menu_abrir(x, y, itens, resposta_icone, 0, i);
}

/* Menú del escritorio vacío (D051): los programas que ya tienen ícono,
 * el Administrador de tareas, la configuración de la pantalla con el submenú de las
 * resoluciones (D066) y el "Acerca de". Cada línea lleva una acción; las de los
 * íconos son el propio índice del ícono. */
enum { AF_TAREFAS = 100, AF_PANTALLA, AF_WIDGETS, AF_WIDGETS_EDITAR, AF_FONDO_SIG, AF_RESOLUCAO = 200, AF_ORD_NOME = 300, AF_ORD_TIPO, AF_ORD_FECHA, AF_ALINHAR, AF_AUTO };
#define RES_MAX 24

static menu_lista_t menu_fundo;
static modo_video_t res_modos[RES_MAX];

/* "Configuración de pantalla": la ventana del programa pantalla, una sola. */
void area_abrir_pantalla(void)
{
    char *argv[] = { "pantalla", "--ventana", NULL };
    gui_abrir_unico("pantalla", "/bin/pantalla", 2, argv);
}

/* Submenú "Resolución": los modos de 32 bits que cambian en caliente, con el
 * actual marcado (D066). Sin cambio en caliente (la placa real, sólo VBE), no hay
 * submenú: la ventana "Pantalla" lo explica y graba para el próximo arranque. Si
 * la lista no cabe en la altura de la pantalla, quedan las menores, y la actual siempre. */
void area_menu_resolucao(menu_lista_t *ml)
{
    static modo_video_t todos[192];
    int n = modos_lista(todos, 192), k = 0, cabe = ((int)video_altura() - 8) / 22 - 1;
    bool tem_atual = false;
    if (cabe > RES_MAX) cabe = RES_MAX;
    for (int i = 0; i < n; i++) {
        if (todos[i].bpp != video_bpp_a_quente() || !(todos[i].flags & (MODO_A_QUENTE | MODO_ATUAL))) continue;
        bool e_atual = (todos[i].flags & MODO_ATUAL) != 0;
        if (k < cabe) { res_modos[k++] = todos[i]; tem_atual |= e_atual; }
        else if (e_atual && !tem_atual) { res_modos[cabe - 1] = todos[i]; tem_atual = true; }
    }
    if (k < 2) return;   /* sólo el modo actual: no hay qué elegir */
    char t[MENU_MAX_TEXTO + 1];
    snformatar(t, sizeof t, ">%s\t%ux%u", _("Resolución"), video_largura(), video_altura());
    menu_lista_linha(ml, t, MENU_NADA, NULL);
    for (int i = 0; i < k; i++) {
        modo_video_t *mv = &res_modos[i];
        bool a_quente = (mv->flags & MODO_A_QUENTE) != 0;
        snformatar(t, sizeof t, "%s%s%ux%u", (mv->flags & MODO_ATUAL) ? "*" : "", a_quente ? "" : "~", mv->largura,
                   mv->altura);
        menu_lista_linha(ml, t, AF_RESOLUCAO + i, NULL);
    }
    menu_lista_linha(ml, "<", MENU_NADA, NULL);
}

/* Cambia la resolución elegida en el submenú, por el mismo camino del
 * SIS_MUDAR_MODO (MUDAR_AGORA, sin grabar). */
bool area_resposta_resolucao(int acao)
{
    if (acao < AF_RESOLUCAO || acao >= AF_RESOLUCAO + RES_MAX) return false;
    modo_video_t *mv = &res_modos[acao - AF_RESOLUCAO];
    if (mv->flags & MODO_ATUAL) return true;
    int r = sis_mudar_modo((uint32_t)mv->largura | (uint32_t)mv->altura << 16, MUDAR_AGORA, 0, 0, 0);
    klog("[GUI] resolucao pelo menu: %ux%u -> %d\n", mv->largura, mv->altura, r);
    if (r < 0) gui_aviso(_("No se pudo cambiar la resolución."));
    return true;
}

/* «Ordenar iconos» (D268): ordena, alinea o activa la organización automática, y lo guarda. */
static void ordenar_por_menu(int acao)
{
    suja_limpar();
    suja_todos();
    const char *que = "";
    if (acao == AF_ORD_NOME) { ordenar(ORD_NOMBRE); que = "por nombre"; }
    else if (acao == AF_ORD_TIPO) { ordenar(ORD_TIPO); que = "por tipo"; }
    else if (acao == AF_ORD_FECHA) { ordenar(ORD_FECHA); que = "por fecha"; }
    else if (acao == AF_ALINHAR) { compactar(false); manual = true; fixar_casillas(); que = "alineado a la rejilla"; }
    else {
        automatica = !automatica;
        if (automatica) ordenar(criterio != ORD_MANUAL ? criterio : ORD_NOMBRE);
        que = automatica ? "organizacion automatica: si" : "organizacion automatica: no";
    }
    suja_todos();
    klog("[ICONOS] ordenar: %s\n", que);
    registrar_casillas("casillas");
    guardar_conf();
    suja_aplicar();
}

static void resposta_fundo(int indice, int janela, int dado)
{
    (void)janela; (void)dado;
    int acao = menu_lista_acao(&menu_fundo, indice);
    if (acao == AF_TAREFAS) gui_abrir_tarefas();
    else if (acao == AF_PANTALLA) area_abrir_pantalla();
    else if (acao == AF_WIDGETS) {   /* D365: el gestor de widgets (un solo ejemplar) */
        char *argv[] = { "widgets", NULL };
        gui_abrir_unico("widgets", "/bin/widgets", 1, argv);
    }
    else if (acao == AF_FONDO_SIG) {   /* D483: el siguiente fondo de la carpeta de rotación (lo hace «configuracion») */
        char *argv[] = { "configuracion", "fondo-siguiente", NULL };
        int pid = processo_executar("/bin/configuracion", 2, argv, NULL);
        klog("[GUI] siguiente fondo -> /bin/configuracion fondo-siguiente (pid %d)\n", pid);
    }
    else if (acao == AF_WIDGETS_EDITAR) gui_widgets_editar(!gui_widgets_editando());
    else if (area_resposta_resolucao(acao)) {}
    else if (acao >= AF_ORD_NOME && acao <= AF_AUTO) ordenar_por_menu(acao);
    else if (acao >= 0 && acao < QTD_ICONES) area_icone_abrir(acao);
}

void area_menu_fundo(int x, int y)
{
    menu_lista_t *ml = &menu_fundo;
    menu_lista_iniciar(ml);
    char t[MENU_MAX_TEXTO + 1];
    menu_lista_linha(ml, _("Terminal"), 1, NULL);
    menu_lista_linha(ml, _("Archivos"), 0, NULL);
    menu_lista_linha(ml, _("Editor"), 2, NULL);
    menu_lista_linha(ml, _("Calculadora"), 3, NULL);
    menu_lista_linha(ml, "-", MENU_NADA, NULL);
    menu_lista_linha(ml, _("Administrador de tareas"), AF_TAREFAS, NULL);
    menu_lista_linha(ml, _("Configuración de pantalla..."), AF_PANTALLA, NULL);
    menu_lista_linha(ml, _("Siguiente fondo"), AF_FONDO_SIG, NULL);   /* D483 */
    menu_lista_linha(ml, _("Añadir widgets..."), AF_WIDGETS, NULL);   /* D365 */
    if (gui_widgets_contar() > 0) {
        snformatar(t, sizeof t, "%s%s", gui_widgets_editando() ? "*" : "", _("Editar widgets"));
        menu_lista_linha(ml, t, AF_WIDGETS_EDITAR, NULL);
    }
    area_menu_resolucao(ml);
    snformatar(t, sizeof t, ">%s", _("Ordenar iconos"));
    menu_lista_linha(ml, t, MENU_NADA, NULL);   /* D268 */
    snformatar(t, sizeof t, "%s%s", criterio == ORD_NOMBRE ? "*" : "", _("Por nombre"));
    menu_lista_linha(ml, t, AF_ORD_NOME, NULL);
    snformatar(t, sizeof t, "%s%s", criterio == ORD_TIPO ? "*" : "", _("Por tipo"));
    menu_lista_linha(ml, t, AF_ORD_TIPO, NULL);
    snformatar(t, sizeof t, "%s%s", criterio == ORD_FECHA ? "*" : "", _("Por fecha"));
    menu_lista_linha(ml, t, AF_ORD_FECHA, NULL);
    menu_lista_linha(ml, _("Alinear a la rejilla"), AF_ALINHAR, NULL);
    snformatar(t, sizeof t, "%s%s", automatica ? "*" : "", _("Organización automática"));
    menu_lista_linha(ml, t, AF_AUTO, NULL);
    menu_lista_linha(ml, "<", MENU_NADA, NULL);
    menu_lista_linha(ml, "-", MENU_NADA, NULL);
    snformatar(t, sizeof t, _("Acerca de %s"), SAGUI_NOME);
    menu_lista_linha(ml, t, 6, NULL);
    menu_abrir(x, y, ml->texto, resposta_fundo, 0, 0);
}

/* D590: soltar archivos sobre un icono abre su programa con el archivo, como en otros escritorios. Solo los iconos de
 * programas que reciben una ruta como argumento (Archivos, Editor, Visor, Paint); el pendrive y los demás lo rechazan. */
bool area_icone_aceita(int i, int tipo)
{
    if (i < 0 || i >= QTD_ICONES || tipo != 1 /* ARR_TIPO_URIS */ || !icone_visivel(i)) return false;
    static const char *const ok[] = { "archivos", "editor", "visor", "paint" };
    for (unsigned k = 0; k < sizeof ok / sizeof ok[0]; k++) if (txt_compara(icones[i].chave, ok[k]) == 0) return true;
    return false;
}

void area_icone_soltar(int i, const char *rutas)
{
    if (!area_icone_aceita(i, 1) || !rutas || rutas[0] != '/') return;
    static char ruta[CAMINHO_MAX];
    size_t n = 0;
    while (rutas[n] && rutas[n] != '\n' && n < sizeof ruta - 1) { ruta[n] = rutas[n]; n++; }
    ruta[n] = 0;
    const char *nome_exe = icones[i].programa;
    for (const char *q = nome_exe; *q; q++) if (*q == '/') nome_exe = q + 1;
    char *argv[] = { (char *)nome_exe, ruta, NULL };
    int pid = processo_executar(icones[i].programa, 2, argv, NULL);
    klog("[GUI] arrastre sobre el icono %s -> %s %s (pid %d)\n", icones[i].nome, icones[i].programa, ruta, pid);
}

/* Abre el programa del ícono (H28). No tiene padre: nadie espera por él. */
void area_icone_abrir(int i)
{
    if (i < 0 || i >= QTD_ICONES) return;
    if (i == ICONE_PENDRIVE) {
        disco_t *d = primeiro_disco();
        if (!d) return;
        int r = disco_montar(d);
        if (r == ERRO_FORMATO) { gui_aviso(_("Este pendrive no está en FAT32, exFAT ni ext2/ext4: formato no soportado.")); return; }
        if (r < 0 && r != ERRO_OCUPADO) { gui_aviso(_("No se pudo montar el pendrive.")); return; }
        /* Abre donde el volumen esté montado (normalmente /usb, D040). */
        static char ponto[CAMINHO_MAX];
        txt_copia_n(ponto, "/usb", sizeof ponto);
        disco_t *v = d->volume;
        if (v && v->montagem) txt_copia_n(ponto, v->montagem->ponto, sizeof ponto);
        char *argv[] = { "arquivos", ponto, NULL };
        int pid = processo_executar("/bin/arquivos", 2, argv, NULL);
        klog("[GUI] icone Pendrive -> /bin/arquivos %s (pid %d)\n", ponto, pid);
        return;
    }
    const char *nome_exe = icones[i].programa;   /* D324: el nombre sin la carpeta (/bin o /apps/bin) */
    for (const char *q = nome_exe; *q; q++) if (*q == '/') nome_exe = q + 1;
    char *argv[] = { (char *)nome_exe, NULL };
    int pid = processo_executar(icones[i].programa, 1, argv, NULL);
    klog("[GUI] icone %s -> %s (pid %d)\n", icones[i].nome, icones[i].programa, pid);
}

/* D540: crea (o quita) un acceso directo a un programa en el escritorio; el icono ocupa la casilla libre más cercana a la esquina. */
bool area_atajo_crear(const char *nome, const char *caminho, const char *processo, const desenho_t *ic)
{
    (void)processo; (void)ic;
    if (!fundo || area_atajo_existe(caminho)) return false;
    if (!idatos_atajo_poner(nome, caminho, true)) return false;
    area_atajos_sincronizar();
    for (int k = 0; k < N_ATAJOS; k++) {
        if (!atajo_on[k] || txt_compara(atajo_prog[k], caminho) != 0) continue;
        int i = ICONE_ATAJO0 + k, c = 0, f = 0;
        if (!livre_perto(0, 0, i, &c, &f)) { idatos_atajo_poner(nome, caminho, false); area_atajos_sincronizar(); return false; }
        ic_c[i] = id_c[i] = c; ic_f[i] = id_f[i] = f;
        manual = true;
        guardar_conf();
        desenhar_fundo();
        gui_redesenhar(0, 0, larg, alt);
        klog("[ICONOS] acceso directo %s en (%d,%d)\n", caminho, c, f);
        return true;
    }
    return false;
}

bool area_atajo_quitar(const char *caminho)
{
    if (!area_atajo_existe(caminho)) return false;
    const char *nome = "";
    for (int k = 0; k < N_ATAJOS; k++) if (atajo_on[k] && txt_compara(atajo_prog[k], caminho) == 0) nome = atajo_nome[k];
    bool r = idatos_atajo_poner(nome, caminho, false);
    area_atajos_sincronizar();
    desenhar_fundo();
    gui_redesenhar(0, 0, larg, alt);
    return r;
}
