// SPDX-License-Identifier: GPL-2.0-or-later
/* inicio.c - los menús Inicio de columnas: «Dos columnas» y «Moderno» (D361, D540).
 *
 * Diseño propio, inspirado en el estilo de los escritorios de principios de los 2000 y de finales de esa década
 * (sin copiar iconos, logotipos ni gráficos de nadie: solo se usa el arte del SaguiOS).
 *
 *   Dos columnas: cabecera con la cuenta (su botón abre el menú de la cuenta) y el buscador; a la izquierda los
 *                 programas anclados, los más usados y «Todos los programas» (por grupos o alfabético con cabeceras de
 *                 letra); a la derecha las carpetas y los lugares del sistema y, abajo, el botón de apagado con su menú.
 *   Moderno:      buscador integrado (arriba o abajo, a elección) y una lista continua (anclados, más usados y todos los
 *                 programas) que se desplaza dentro del menú; columna derecha oscura con el botón de la cuenta, los
 *                 lugares y el botón de apagado abajo. Translúcido (mezcla con lo que hay debajo) o con un degradado.
 *
 * D540: anclar programas (clic derecho), buscador de programas, páginas de Configuración, documentos recientes y acciones
 * (agrupados por tipo; Intro abre el primero), iconos grandes, documentos recientes por programa (al pasar el ratón o con
 * la flecha derecha), menús contextuales, animación de apertura de 120 ms y el color de acento del sistema.
 *
 * Como el menú contextual (menu.c), no es una ventana: se dibuja por encima de todo en el mismo gui_mostrar,
 * se queda con el ratón y el teclado mientras está abierto, y avisa a barra.c al cerrarse (acción o -1). El
 * panel se vuelve a componer entero en cada cambio (la mezcla con el fondo solo es correcta si lo de debajo
 * se recompone también, como la sombra de menu.c). */
#include "gui.h"
#include "aparencia.h"
#include "cristal.h"
#include "console.h"
#include "esquemas.h"
#include "idioma.h"
#include "mouse.h"
#include "relogio.h"
#include "teclado.h"
#include "texto.h"
#include "video.h"

#define LIN_ITEM_P 24      /* altura de una línea con icono de 16 */
#define LIN_ITEM_G 40      /* y con icono de 32 */
#define LIN_TIT    22
#define LIN_SEP    9
#define LIN_TODOS  28
#define LIN_GRID   62
#define CEL_L      66      /* ancho de una casilla de la cuadrícula de anclados */
#define MAX_LIN    480
#define BUSCA_MAX  31
#define SOMBRA     4
#define BARRA_INF  34      /* franja de abajo del estilo Moderno: el buscador a la izquierda y los botones a la derecha */
#define BOTON_L    26
#define BOTON_W    46      /* el botón de apagado: icono y flecha */
#define CUENTA_A   44      /* alto del botón de la cuenta (Moderno) */
#define LIN_LUGAR  25
#define LIN_POP    24
#define ANIM_TIQUES 12     /* 120 ms */
#define HOVER_TIQUES 45    /* el ratón quieto sobre un programa con recientes los abre */
#define MAX_PIN    24

enum { L_ITEM, L_TIT, L_CAB, L_SEP, L_TODOS, L_ATRAS, L_VACIO, L_GRID, L_VISTA };
enum { TT_ANCLADOS = 1, TT_USADOS, TT_PROGS, TT_AJUSTES, TT_DOCS, TT_ACCIONES, TT_AYUDA_ANCLAR, TT_RECIENTES };
typedef struct { uint8_t tipo; int16_t item; int16_t grupo; } linha_t;

enum { PP_ACCION, PP_FIJAR, PP_QUITAR };
typedef struct { char texto[48]; int tipo; int val; const desenho_t *ic; } pop_item_t;

enum { Z_LISTA, Z_LUGARES, Z_ENERGIA, Z_CUENTA };

static struct {
    bool aberto;
    inicio_pedido_t p;
    int x, y, l, a;                 /* el panel entero */
    int esq_x, esq_y, esq_l, esq_a; /* la lista de la izquierda */
    int dir_x, dir_y, dir_l, dir_a; /* la columna de la derecha */
    int busca_x, busca_y, busca_l, busca_a;   /* el buscador */
    int cab_a, rod_a;               /* alturas de la cabecera y del pie (Dos columnas) */
    int cta_x, cta_y, cta_l, cta_a; /* el botón de la cuenta */
    int en_x, en_y;                 /* el botón de apagado */
    linha_t lin[MAX_LIN];
    int nlin;
    int alt_total;                  /* altura de todas las líneas, para el desplazamiento */
    int rolo;                       /* desplazamiento de la lista, en píxeles */
    int col, sel, gsel;             /* zona con el resalte, línea/índice en ella y columna dentro de una fila de anclados */
    bool todos;                     /* Dos columnas: enseñando «Todos los programas» */
    bool alfa;                      /* «Todos los programas» alfabético */
    bool expandido[12];
    char busca[BUSCA_MAX + 1];
    int nbusca;
    int lugar[24], nlugar;          /* índices a itens[] de la columna derecha */
    int energia[6], nenergia;       /* menú del botón de apagado */
    int cuenta[6], ncuenta;         /* menú del botón de la cuenta */
    int pinv[MAX_PIN], npin;        /* índices a itens[] de los programas anclados */
    int gcols;
    int alfv[INICIO_MAX], nalf;     /* los programas por orden alfabético */
    /* menú emergente (contextual, recientes, cuenta, apagado) */
    struct { bool abierto, hover; pop_item_t it[10]; int n, sel, x, y, l, a, origen; } pop;
    /* animación de apertura */
    bool anim; uint32_t anim_t0;
    /* el ratón quieto sobre una línea */
    int hov_k, hov_g; uint32_t hov_t0;
    int tip_item;                   /* casilla de anclados con el ratón encima (para la etiqueta) */
} S;

bool inicio_painel_aberto(void) { return S.aberto; }
void inicio_painel_retangulo(int *x, int *y, int *l, int *a)
{
    *x = S.aberto ? S.x : 0; *y = S.aberto ? S.y : 0; *l = S.aberto ? S.l : 0; *a = S.aberto ? S.a : 0;
}

static bool moderno(void) { return S.p.estilo == BC_MENU_MODERNO; }
static const inicio_item_t *it(int i) { return &S.p.itens[i]; }
static int lin_item(void) { return S.p.iconos_grandes ? LIN_ITEM_G : LIN_ITEM_P; }

static void sujar(void) { gui_redesenhar(S.x, S.y, S.l + SOMBRA, S.a + SOMBRA); }

/* ------------------------------------------------------------ texto: búsqueda y orden */

/* Minúscula sin acento (Latin-1): para buscar y para ordenar. */
static char dobra(char c)
{
    unsigned char u = (unsigned char)c;
    if (u >= 'A' && u <= 'Z') return (char)(u + 32);
    if ((u >= 0xC0 && u <= 0xC5) || (u >= 0xE0 && u <= 0xE5)) return 'a';
    if (u == 0xC7 || u == 0xE7) return 'c';
    if ((u >= 0xC8 && u <= 0xCB) || (u >= 0xE8 && u <= 0xEB)) return 'e';
    if ((u >= 0xCC && u <= 0xCF) || (u >= 0xEC && u <= 0xEF)) return 'i';
    if (u == 0xD1 || u == 0xF1) return 'n';
    if ((u >= 0xD2 && u <= 0xD6) || (u >= 0xF2 && u <= 0xF6)) return 'o';
    if ((u >= 0xD9 && u <= 0xDC) || (u >= 0xF9 && u <= 0xFC)) return 'u';
    if (u == 0xDD || u == 0xFD || u == 0xFF) return 'y';
    return c;
}
static bool contem(const char *t, const char *q)
{
    for (; *t; t++) {
        int k = 0;
        while (q[k] && t[k] && dobra(t[k]) == dobra(q[k])) k++;
        if (!q[k]) return true;
    }
    return false;
}
static int compara_nome(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = dobra(*a), y = dobra(*b);
        if (x != y) return (unsigned char)x < (unsigned char)y ? -1 : 1;
    }
    return *a ? 1 : *b ? -1 : 0;
}
static char letra_de(const char *t)
{
    char c = dobra(t[0]);
    return c >= 'a' && c <= 'z' ? (char)(c - 32) : '#';
}

/* ------------------------------------------------------------ los programas y lo que se sabe de ellos */

static int item_por_proc(const char *proc)
{
    for (int i = 0; i < S.p.n; i++) if (it(i)->grupo >= 0 && it(i)->proc[0] && !txt_compara(it(i)->proc, proc)) return i;
    return -1;
}
static bool anclado(int item) { return it(item)->proc[0] && idatos_es_fijado(it(item)->proc); }
static bool eh_programa(int item) { return it(item)->proc[0] && it(item)->acao >= 0 && it(item)->acao < 100 && (it(item)->grupo >= 0 || it(item)->grupo == IG_FREQ); }
static int n_recientes_de(const char *proc)
{
    if (!S.p.recientes || !proc[0]) return 0;
    int n = 0;
    for (int i = 0; i < S.p.n; i++) if (it(i)->grupo == IG_DOC && !txt_compara(it(i)->proc, proc)) n++;
    return n;
}

/* ------------------------------------------------------------ las líneas de la lista */

static void add(int tipo, int item, int grupo)
{
    if (S.nlin >= MAX_LIN) return;
    S.lin[S.nlin++] = (linha_t){ (uint8_t)tipo, (int16_t)item, (int16_t)grupo };
}

static int altura_lin(const linha_t *l)
{
    switch (l->tipo) {
    case L_ITEM: return lin_item();
    case L_TIT: case L_CAB: case L_VACIO: return LIN_TIT;
    case L_SEP: return LIN_SEP;
    case L_GRID: return LIN_GRID;
    default: return LIN_TODOS;
    }
}
static bool arvore(void) { return !moderno() && S.todos && !S.alfa && !S.nbusca; }   /* cabeceras de grupo que se despliegan */
static bool escolhivel(const linha_t *l)
{
    return l->tipo == L_ITEM || l->tipo == L_TODOS || l->tipo == L_ATRAS || l->tipo == L_VISTA || l->tipo == L_GRID || (l->tipo == L_CAB && arvore());
}

static void rolo_ajustar(void);

/* «Todos los programas»: por grupos o alfabético con una cabecera por letra. */
static void todos_lineas(void)
{
    if (S.alfa) {
        char ult = 0;
        for (int k = 0; k < S.nalf; k++) {
            char c = letra_de(it(S.alfv[k])->texto);
            if (c != ult) { add(L_TIT, 0, c); ult = c; }
            add(L_ITEM, S.alfv[k], 0);
        }
        return;
    }
    for (int g = 0; g < S.p.ngrupos; g++) {
        bool tem = false;
        for (int i = 0; i < S.p.n && !tem; i++) tem = it(i)->grupo == g;
        if (!tem) continue;
        add(L_CAB, 0, g);
        if (moderno() || S.expandido[g])
            for (int i = 0; i < S.p.n; i++) if (it(i)->grupo == g) add(L_ITEM, i, g);
    }
}

static int busca_grupo(int tit, int grupo_item, int max, bool por_prog)
{
    int n = 0, cab = -1;
    for (int i = 0; i < S.p.n && n < max; i++) {
        bool es = por_prog ? it(i)->grupo >= 0 : it(i)->grupo == grupo_item;
        if (!es) continue;
        if (!(contem(it(i)->texto, S.busca) || (it(i)->claves[0] && contem(it(i)->claves, S.busca)) || (por_prog && it(i)->proc[0] && contem(it(i)->proc, S.busca)))) continue;
        if (cab < 0) { cab = S.nlin; add(L_TIT, 0, tit); }
        add(L_ITEM, i, 0);
        n++;
    }
    return n;
}

static void reconstruir(void)
{
    S.nlin = 0;
    S.npin = 0;
    for (int k = 0; k < idatos_nfijados() && S.npin < MAX_PIN; k++) {
        int i = item_por_proc(idatos_fijado(k));
        if (i >= 0) S.pinv[S.npin++] = i;
    }
    if (S.nbusca) {
        int n = busca_grupo(TT_PROGS, 0, 8, true);
        n += busca_grupo(TT_AJUSTES, IG_AJUSTE, 5, false);
        if (S.p.recientes) n += busca_grupo(TT_DOCS, IG_DOC, 5, false);
        n += busca_grupo(TT_ACCIONES, IG_ACCION, 5, false);
        if (!n) add(L_VACIO, 0, 0);
    } else if (!moderno() && S.todos) {
        add(L_ATRAS, 0, 0);
        add(L_VISTA, 0, 0);
        todos_lineas();
    } else {
        add(L_TIT, 0, TT_ANCLADOS);
        if (S.npin) for (int k = 0; k < S.npin; k += S.gcols) add(L_GRID, k, S.npin - k < S.gcols ? S.npin - k : S.gcols);
        else add(L_TIT, 0, TT_AYUDA_ANCLAR);
        int usados[8], nu = 0;
        for (int i = 0; i < S.p.n && nu < S.p.nusados && nu < 8; i++)
            if (it(i)->grupo == IG_FREQ && !anclado(i)) usados[nu++] = i;
        if (nu) {
            add(L_TIT, 0, TT_USADOS);
            for (int k = 0; k < nu; k++) add(L_ITEM, usados[k], 0);
        }
        add(L_SEP, 0, 0);
        if (moderno()) { add(L_VISTA, 0, 0); todos_lineas(); }
        else add(L_TODOS, 0, 0);
    }
    S.alt_total = 0;
    for (int k = 0; k < S.nlin; k++) S.alt_total += altura_lin(&S.lin[k]);
    rolo_ajustar();
}

static int topo_lin(int k)
{
    int y = 0;
    for (int q = 0; q < k; q++) y += altura_lin(&S.lin[q]);
    return y;
}

/* El desplazamiento siempre cae en el borde de arriba de una línea (y la última línea de abajo se ve entera):
 * así nunca queda una línea cortada. rolo_max es el menor borde que deja la lista hasta el final. */
static int rolo_max(void)
{
    if (S.alt_total <= S.esq_a) return 0;
    int y = 0;
    for (int k = 0; k < S.nlin; k++) {
        if (y >= S.alt_total - S.esq_a) return y;
        y += altura_lin(&S.lin[k]);
    }
    return y;
}

static void rolo_ajustar(void)
{
    int y = 0, m = rolo_max();
    for (int k = 0; k < S.nlin && y < S.rolo; k++) y += altura_lin(&S.lin[k]);   /* el borde de línea a partir de rolo */
    S.rolo = y > m ? m : y;
}

/* ¿La línea que empieza en y (relativo a la lista) y mide h se ve entera? */
static bool lin_inteira(int y, int h) { return y >= S.esq_y && y + h <= S.esq_y + S.esq_a; }

/* La línea de la lista bajo el punto, o -1. */
static int lin_em(int px, int py)
{
    if (px < S.esq_x || px >= S.esq_x + S.esq_l || py < S.esq_y || py >= S.esq_y + S.esq_a) return -1;
    int y = S.esq_y - S.rolo;
    for (int k = 0; k < S.nlin; k++) {
        int h = altura_lin(&S.lin[k]);
        if (py >= y && py < y + h) return lin_inteira(y, h) ? k : -1;
        y += h;
    }
    return -1;
}

static int y_lin(int k) { return S.esq_y - S.rolo + topo_lin(k); }

/* La columna de la cuadrícula bajo x, o -1. */
static int grid_col(int k, int px)
{
    int c = (px - (S.esq_x + 6)) / CEL_L;
    return px >= S.esq_x + 6 && c >= 0 && c < S.lin[k].grupo ? c : -1;
}

/* El elemento (índice a itens[]) de una línea (y, en una fila de anclados, de la columna c). */
static int item_de_lin(int k, int c)
{
    if (k < 0 || k >= S.nlin) return -1;
    if (S.lin[k].tipo == L_ITEM) return S.lin[k].item;
    if (S.lin[k].tipo == L_GRID && c >= 0 && c < S.lin[k].grupo && S.lin[k].item + c < S.npin) return S.pinv[S.lin[k].item + c];
    return -1;
}

/* Que la línea k se vea entera. */
static void ver_lin(int k)
{
    if (k < 0 || k >= S.nlin) return;
    int t = topo_lin(k), h = altura_lin(&S.lin[k]);
    if (t < S.rolo) S.rolo = t;
    for (int q = 0; t + h > S.rolo + S.esq_a && q < S.nlin; q++) {   /* sube de línea en línea hasta que quepa entera */
        int y = 0, n = 0;
        while (n < S.nlin && y <= S.rolo) y += altura_lin(&S.lin[n++]);
        S.rolo = y;
    }
    rolo_ajustar();
}

static int primeira_escolhivel(int de, int passo)
{
    for (int k = de; k >= 0 && k < S.nlin; k += passo) if (escolhivel(&S.lin[k])) return k;
    return -1;
}

/* ------------------------------------------------------------ geometría */

static void geometria(void)
{
    int L = (int)video_largura(), A = (int)video_altura();
    S.nlugar = S.nenergia = S.ncuenta = 0;
    for (int i = 0; i < S.p.n; i++) {
        if (it(i)->grupo == IG_LUGAR && S.nlugar < 24) S.lugar[S.nlugar++] = i;
        if (it(i)->grupo == IG_ENERGIA && S.nenergia < 6) S.energia[S.nenergia++] = i;
        if (it(i)->grupo == IG_CUENTA && S.ncuenta < 6) S.cuenta[S.ncuenta++] = i;
    }
    int max_a = A - S.p.alt_barra - 4;
    if (!moderno()) {
        S.l = 500; S.cab_a = 54; S.rod_a = 36;
        S.a = 540;
    } else {
        S.l = 540; S.cab_a = 0; S.rod_a = 0;
        S.a = 540;
    }
    if (S.a > max_a) S.a = max_a;
    if (S.l > L) S.l = L;
    S.x = S.p.x;
    if (S.x + S.l > L) S.x = L - S.l;
    if (S.x < 0) S.x = 0;
    S.y = S.p.acima ? S.p.y_barra - S.a : S.p.y_barra + S.p.alt_barra;
    if (S.y < 0) S.y = 0;
    if (!moderno()) {
        int corpo = S.a - S.cab_a - S.rod_a;
        S.esq_x = S.x + 1; S.esq_y = S.y + S.cab_a; S.esq_l = 278; S.esq_a = corpo;
        S.dir_x = S.x + 279; S.dir_y = S.y + S.cab_a; S.dir_l = S.l - 280; S.dir_a = corpo;
        S.busca_l = 190; S.busca_a = 24; S.busca_x = S.x + S.l - S.busca_l - 8; S.busca_y = S.y + 15;
        S.cta_x = S.x + 4; S.cta_y = S.y + 4; S.cta_l = S.busca_x - 12 - S.x; S.cta_a = S.cab_a - 8;
        S.en_x = S.x + S.l - 8 - BOTON_W; S.en_y = S.y + S.a - S.rod_a + (S.rod_a - BOTON_L) / 2;
    } else {
        int bh = BARRA_INF;
        int esq_l = 292;
        S.busca_l = esq_l - 12; S.busca_a = 24; S.busca_x = S.x + 6;   /* solo en la columna de la izquierda, con 6 px de margen */
        S.busca_y = S.p.buscador_abajo ? S.y + S.a - bh + (bh - 24) / 2 : S.y + 5;
        S.esq_x = S.x + 1; S.esq_l = esq_l;
        S.esq_y = S.p.buscador_abajo ? S.y + 1 : S.y + bh;
        S.esq_a = S.a - bh - 1;
        S.dir_x = S.x + esq_l + 1; S.dir_y = S.y + 1; S.dir_l = S.l - esq_l - 2; S.dir_a = S.a - 2;
        S.cta_x = S.dir_x + 6; S.cta_y = S.dir_y + 6; S.cta_l = S.dir_l - 12; S.cta_a = CUENTA_A;
        S.en_x = S.dir_x + S.dir_l - 8 - BOTON_W; S.en_y = S.y + S.a - BARRA_INF + (BARRA_INF - BOTON_L) / 2;
    }
    S.gcols = (S.esq_l - 12) / CEL_L;
    if (S.gcols < 1) S.gcols = 1;
    if (S.gcols > MAX_PIN) S.gcols = MAX_PIN;
}

static int lugar_y0(void) { return moderno() ? S.cta_y + S.cta_a + 8 : S.dir_y + 8; }
static int lugar_em(int px, int py)
{
    if (px < S.dir_x || px >= S.dir_x + S.dir_l) return -1;
    int y = lugar_y0();
    for (int k = 0; k < S.nlugar; k++, y += LIN_LUGAR) {
        if (y + LIN_LUGAR > (moderno() ? S.y + S.a - BARRA_INF : S.dir_y + S.dir_a)) break;   /* no se ve: no se elige */
        if (py >= y && py < y + LIN_LUGAR) return k;
    }
    return -1;
}
static bool en_boton(int px, int py) { return S.nenergia && px >= S.en_x && px < S.en_x + BOTON_W && py >= S.en_y && py < S.en_y + BOTON_L; }
static bool en_cuenta(int px, int py) { return px >= S.cta_x && px < S.cta_x + S.cta_l && py >= S.cta_y && py < S.cta_y + S.cta_a; }

/* ------------------------------------------------------------ menús emergentes */

static void pop_fechar(void)
{
    if (!S.pop.abierto) return;
    S.pop.abierto = false;
    sujar();
}

static void pop_add(const char *texto, int tipo, int val, const desenho_t *ic)
{
    if (S.pop.n >= 10) return;
    pop_item_t *q = &S.pop.it[S.pop.n++];
    txt_copia_n(q->texto, texto, sizeof q->texto);
    q->tipo = tipo; q->val = val; q->ic = ic;
}

/* Lo coloca (x, y es la esquina de arriba a la izquierda) dentro del panel y lo abre. */
static void pop_abrir(int x, int y, bool hover, int origen)
{
    int w = 0;
    for (int k = 0; k < S.pop.n; k++) {
        int tw = (int)txt_tamanho(S.pop.it[k].texto) * 8 + 34;
        if (tw > w) w = tw;
    }
    if (w > 340) w = 340;
    if (w < 120) w = 120;
    int h = S.pop.n * LIN_POP + 6;
    if (x + w > S.x + S.l - 2) x = S.x + S.l - 2 - w;
    if (y + h > S.y + S.a - 2) y = S.y + S.a - 2 - h;
    if (x < S.x + 2) x = S.x + 2;
    if (y < S.y + 2) y = S.y + 2;
    S.pop.abierto = true; S.pop.hover = hover; S.pop.origen = origen;
    S.pop.x = x; S.pop.y = y; S.pop.l = w; S.pop.a = h;
    S.pop.sel = hover ? -1 : 0;
    sujar();
}

static int pop_em(int px, int py)
{
    if (!S.pop.abierto || px < S.pop.x || px >= S.pop.x + S.pop.l || py < S.pop.y + 3 || py >= S.pop.y + 3 + S.pop.n * LIN_POP) return -1;
    return (py - S.pop.y - 3) / LIN_POP;
}

static void fechar(int acao);

/* Menú contextual de un programa, de un resultado o de una casilla de anclados. */
static void pop_contexto(int item, int x, int y)
{
    if (item < 0) return;
    S.pop.n = 0;
    const inicio_item_t *q = it(item);
    pop_add(_("Abrir"), PP_ACCION, q->acao, NULL);
    if (eh_programa(item)) {
        if (anclado(item)) pop_add(_("Quitar de Inicio"), PP_QUITAR, item, NULL);
        else pop_add(_("Anclar a Inicio"), PP_FIJAR, item, NULL);
        if (barra_programa_tem_atajo(q->acao)) pop_add(_("Quitar el acceso directo del escritorio"), PP_ACCION, INICIO_ACC_QUITAR + q->acao, NULL);
        else pop_add(_("Crear acceso directo en el escritorio"), PP_ACCION, INICIO_ACC_ATAJO + q->acao, NULL);
        pop_add(_("Abrir la carpeta del programa"), PP_ACCION, INICIO_ACC_CARPETA + q->acao, NULL);
    }
    if (n_recientes_de(q->proc)) pop_add(_("Documentos recientes"), PP_ACCION, -2 - item, NULL);   /* abre la lista */
    klog("[GUI] inicio menu contextual de '%s' (%d entradas)\n", q->texto, S.pop.n);
    pop_abrir(x, y, false, item);
}

/* Los documentos recientes de un programa (como un submenú pegado a su línea). */
static void pop_recientes(int item, int x, int y, bool hover)
{
    S.pop.n = 0;
    for (int i = 0; i < S.p.n && S.pop.n < 8; i++)
        if (it(i)->grupo == IG_DOC && !txt_compara(it(i)->proc, it(item)->proc)) pop_add(it(i)->texto, PP_ACCION, it(i)->acao, NULL);
    if (!S.pop.n) return;
    klog("[GUI] inicio recientes de '%s': %d\n", it(item)->texto, S.pop.n);
    pop_abrir(x, y, hover, item);
}

/* Los menús de los botones de la cuenta y de apagado. */
static void pop_botao(bool energia)
{
    S.pop.n = 0;
    const int *v = energia ? S.energia : S.cuenta;
    int n = energia ? S.nenergia : S.ncuenta;
    for (int k = 0; k < n; k++) pop_add(it(v[k])->texto, PP_ACCION, it(v[k])->acao, NULL);
    if (!S.pop.n) return;
    int w = 0;
    for (int k = 0; k < S.pop.n; k++) { int tw = (int)txt_tamanho(S.pop.it[k].texto) * 8 + 34; if (tw > w) w = tw; }
    if (energia) pop_abrir(S.en_x + BOTON_W - (w < 120 ? 120 : w), S.en_y - S.pop.n * LIN_POP - 10, false, -1);
    else pop_abrir(S.cta_x, S.cta_y + S.cta_a + 2, false, -1);
    klog("[GUI] inicio menu de %s (%d entradas)\n", energia ? "apagado" : "cuenta", S.pop.n);
}

static void destacar(int zona, int sel);

static void pop_activar(int k)
{
    if (k < 0 || k >= S.pop.n) return;
    pop_item_t q = S.pop.it[k];
    if (q.tipo == PP_FIJAR || q.tipo == PP_QUITAR) {
        idatos_fijar(it(q.val)->proc, q.tipo == PP_FIJAR);
        pop_fechar();
        reconstruir();
        if (S.sel >= S.nlin) S.sel = S.nlin - 1;
        sujar();
        return;
    }
    if (q.val <= -2) {   /* «Documentos recientes» desde el menú contextual */
        int item = -2 - q.val, x = S.pop.x + S.pop.l - 4, y = S.pop.y + k * LIN_POP;
        pop_fechar();
        pop_recientes(item, x, y, false);
        return;
    }
    pop_fechar();
    fechar(q.val);
}

/* ------------------------------------------------------------ abrir y cerrar */

static void ordenar_alfa(void)
{
    S.nalf = 0;
    for (int i = 0; i < S.p.n && S.nalf < INICIO_MAX; i++) {
        if (it(i)->grupo < 0) continue;
        int k = S.nalf++;
        while (k > 0 && compara_nome(it(S.alfv[k - 1])->texto, it(i)->texto) > 0) { S.alfv[k] = S.alfv[k - 1]; k--; }
        S.alfv[k] = i;
    }
}

static void log_lineas(void);
static void texto_cabe(char *dst, int max, const char *src, int px);

bool inicio_painel_abrir(const inicio_pedido_t *p)
{
    if (!gui_ativa() || p->n <= 0) return false;
    S.p = *p;
    S.aberto = true;
    S.rolo = 0;
    S.todos = false;
    S.alfa = p->todos_alfa;
    S.nbusca = 0;
    S.busca[0] = 0;
    S.pop.abierto = false;
    S.hov_k = -1;
    S.tip_item = -1;
    for (int g = 0; g < 12; g++) S.expandido[g] = false;
    idatos_cargar();
    ordenar_alfa();
    geometria();
    reconstruir();
    S.col = Z_LISTA;
    S.gsel = 0;
    S.sel = S.p.teclado ? primeira_escolhivel(0, 1) : -1;
    S.anim = p->animar;
    S.anim_t0 = relogio_tiques();
    sujar();
    {   /* el diseño, para las pruebas: el buscador y los botones no se solapan ni se salen de su columna */
        char b[260];
        snformatar(b, sizeof b, "busca=(%d,%d,%d,%d) lista=(%d,%d,%d,%d) dir=(%d,%d,%d,%d) botoes=(%d,%d,%d,%d) cuenta=(%d,%d,%d,%d)", S.busca_x, S.busca_y, S.busca_l,
                   S.busca_a, S.esq_x, S.esq_y, S.esq_l, S.esq_a, S.dir_x, S.dir_y, S.dir_l, S.dir_a, S.en_x, S.en_y, BOTON_W, BOTON_L,
                   S.cta_x, S.cta_y, S.cta_l, S.cta_a);
        klog("[GUI] inicio diseno %s\n", b);
    }
    log_lineas();
    klog("[GUI] inicio painel aberto estilo %d em (%d,%d) %dx%d, %d linhas, %d lugares, %d anclados%s\n", S.p.estilo, S.x, S.y, S.l, S.a, S.nlin, S.nlugar,
         S.npin, S.anim ? ", con animacion" : "");
    return true;
}

static void fechar(int acao)
{
    if (!S.aberto) return;
    sujar();
    S.aberto = false;
    S.anim = false;
    S.pop.abierto = false;
    void (*r)(int) = S.p.acao;
    klog("[GUI] inicio painel fechado (acao %d)\n", acao);
    if (r) r(acao);
}

void inicio_painel_fechar(void) { fechar(-1); }

void inicio_painel_tique(void)
{
    if (!S.aberto) return;
    uint32_t agora = relogio_tiques();
    if (S.anim) {
        if ((uint32_t)(agora - S.anim_t0) >= ANIM_TIQUES) {
            S.anim = false;
            klog("[GUI] inicio animacion terminada (%u ms)\n", (unsigned)(agora - S.anim_t0) * 10u);
        }
        sujar();
    }
    /* el ratón quieto sobre un programa con recientes los enseña */
    if (S.hov_k >= 0 && !S.pop.abierto && (uint32_t)(agora - S.hov_t0) >= HOVER_TIQUES) {
        int item = item_de_lin(S.hov_k, S.hov_g);
        if (item >= 0 && eh_programa(item) && n_recientes_de(it(item)->proc)) {
            int y = y_lin(S.hov_k);
            int x = S.esq_x + S.esq_l - 6;
            pop_recientes(item, x, y, true);
        }
        S.hov_k = -1;
    }
}

/* ------------------------------------------------------------ ratón */

static void destacar(int zona, int sel)
{
    if (zona == S.col && sel == S.sel) return;
    S.col = zona;
    S.sel = sel;
    sujar();
}

static void ativar_lin(int k, int c)
{
    if (k < 0 || k >= S.nlin) return;
    linha_t *l = &S.lin[k];
    if (l->tipo == L_ITEM) { fechar(it(l->item)->acao); return; }
    if (l->tipo == L_GRID) { int i = item_de_lin(k, c); if (i >= 0) fechar(it(i)->acao); return; }
    if (l->tipo == L_TODOS) { klog("[GUI] inicio: todos os programas (%s)\n", S.alfa ? "alfabetico" : "por grupos"); S.todos = true; S.rolo = 0; reconstruir(); S.sel = primeira_escolhivel(0, 1); sujar(); return; }
    if (l->tipo == L_ATRAS) { klog("[GUI] inicio: de volta aos mais usados\n"); S.todos = false; S.rolo = 0; reconstruir(); S.sel = primeira_escolhivel(0, 1); sujar(); return; }
    if (l->tipo == L_VISTA) {
        S.alfa = !S.alfa;
        klog("[GUI] inicio: todos os programas %s\n", S.alfa ? "alfabetico" : "por grupos");
        reconstruir();
        if (S.sel >= S.nlin) S.sel = S.nlin - 1;
        sujar();
        return;
    }
    if (l->tipo == L_CAB && arvore()) {
        S.expandido[l->grupo] = !S.expandido[l->grupo];
        klog("[GUI] inicio: grupo %d %s\n", l->grupo, S.expandido[l->grupo] ? "aberto" : "fechado");
        reconstruir();
        sujar();
    }
}

bool inicio_painel_mouse(int x, int y, unsigned botoes, unsigned mudaram)
{
    if (!S.aberto) return false;
    unsigned apertou = mudaram & botoes;
    bool dentro = x >= S.x && x < S.x + S.l && y >= S.y && y < S.y + S.a;
    /* un menú emergente se queda con el ratón mientras está abierto */
    if (S.pop.abierto) {
        int p = pop_em(x, y);
        if (!apertou) {
            if (p >= 0 && p != S.pop.sel) { S.pop.sel = p; sujar(); }
            else if (p < 0 && S.pop.hover) {   /* el ratón se fue de la lista y de la línea de origen: se cierra */
                int k = lin_em(x, y);
                int ck = k >= 0 && S.lin[k].tipo == L_GRID ? grid_col(k, x) : 0;
                if (!(k >= 0 && item_de_lin(k, ck) == S.pop.origen)) pop_fechar();
            }
            return true;
        }
        if (p >= 0) { if (mudaram & BOTAO_ESQUERDO) pop_activar(p); return true; }
        pop_fechar();
        return true;   /* el clic que cierra el menú no hace nada más */
    }
    int k = lin_em(x, y), q = lugar_em(x, y);
    bool bt = en_boton(x, y), ct = en_cuenta(x, y);
    int c = k >= 0 && S.lin[k].tipo == L_GRID ? grid_col(k, x) : 0;
    if (!apertou) {
        if (!dentro) return true;
        if (k >= 0 && escolhivel(&S.lin[k])) {
            if (S.lin[k].tipo == L_GRID) { if (c >= 0) { S.gsel = c; destacar(Z_LISTA, k); S.tip_item = item_de_lin(k, c); sujar(); } }
            else { S.tip_item = -1; destacar(Z_LISTA, k); }
            if (S.hov_k != k || S.hov_g != c) { S.hov_k = k; S.hov_g = c; S.hov_t0 = relogio_tiques(); }
        } else {
            S.hov_k = -1;
            if (q >= 0) destacar(Z_LUGARES, q);
            else if (bt) destacar(Z_ENERGIA, 0);
            else if (ct) destacar(Z_CUENTA, 0);
            else if (S.sel >= 0 && S.col == Z_LISTA && !(x >= S.esq_x && x < S.esq_x + S.esq_l)) destacar(Z_LISTA, -1);
        }
        return true;
    }
    if (!dentro) { fechar(-1); return true; }   /* clic fuera: cierra y el clic muere aquí, como en menu.c */
    if (mudaram & BOTAO_DIREITO) {   /* clic derecho: menú contextual */
        int item = item_de_lin(k, c);
        if (item >= 0) pop_contexto(item, x, y);
        return true;
    }
    if (!(mudaram & BOTAO_ESQUERDO)) return true;
    if (k >= 0) {
        int item = item_de_lin(k, c);
        /* la flechita del final de un programa con recientes abre su lista */
        if (S.lin[k].tipo == L_ITEM && item >= 0 && eh_programa(item) && n_recientes_de(it(item)->proc) && x >= S.esq_x + S.esq_l - 22) {
            pop_recientes(item, S.esq_x + S.esq_l - 6, y_lin(k), false);
            return true;
        }
        ativar_lin(k, c);
    }
    else if (q >= 0) fechar(it(S.lugar[q])->acao);
    else if (bt) pop_botao(true);
    else if (ct) pop_botao(false);
    return true;
}

bool inicio_painel_roda(int dz)
{
    if (!S.aberto) return false;
    if (S.pop.abierto) pop_fechar();
    /* dz > 0: rueda hacia abajo; de tres en tres líneas, siempre sobre el borde de una línea */
    int k = 0, y = 0;
    while (k < S.nlin && y < S.rolo) y += altura_lin(&S.lin[k++]);
    k += dz * 3;
    if (k < 0) k = 0;
    if (k > S.nlin - 1) k = S.nlin - 1;
    S.rolo = topo_lin(k);
    rolo_ajustar();
    sujar();
    return true;
}

/* ------------------------------------------------------------ teclado */

static void mover(int passo)
{
    if (S.col == Z_LISTA) {
        int k = S.sel < 0 ? (passo > 0 ? primeira_escolhivel(0, 1) : primeira_escolhivel(S.nlin - 1, -1)) : primeira_escolhivel(S.sel + passo, passo);
        if (k >= 0) { S.sel = k; if (S.lin[k].tipo == L_GRID && S.gsel >= S.lin[k].grupo) S.gsel = S.lin[k].grupo - 1; ver_lin(k); sujar(); }
    } else if (S.col == Z_LUGARES) {
        int n = S.sel + passo;
        if (S.sel < 0) n = passo > 0 ? 0 : S.nlugar - 1;
        if (n >= 0 && n < S.nlugar) { S.sel = n; sujar(); }
    }
}

/* Para las pruebas: las líneas de la lista con su y (relativa a la lista, sin desplazar) y su alto. */
static void log_lineas(void)
{
    char b[400];
    int u = snformatar(b, sizeof b, "%s", "");
    for (int k = 0; k < S.nlin && u < (int)sizeof b - 70; k++) {
        const linha_t *l = &S.lin[k];
        char nm[24];
        if (l->tipo == L_ITEM) texto_cabe(nm, sizeof nm, it(l->item)->texto, 160);
        else if (l->tipo == L_GRID) txt_copia_n(nm, "cuadricula", sizeof nm);
        else if (l->tipo == L_TIT) txt_copia_n(nm, "titulo", sizeof nm);
        else if (l->tipo == L_CAB) txt_copia_n(nm, "grupo", sizeof nm);
        else txt_copia_n(nm, "otro", sizeof nm);
        u += snformatar(b + u, sizeof b - (size_t)u, "%s%s@%d+%d", k ? "|" : "", nm, topo_lin(k), altura_lin(l));
    }
    klog("[GUI] inicio lineas: %s\n", b);
}

static void busca_mudou(void)
{
    S.rolo = 0;
    S.todos = false;
    reconstruir();
    S.col = Z_LISTA;
    S.sel = primeira_escolhivel(0, 1);   /* Intro abre el primero */
    int n = 0;
    for (int k = 0; k < S.nlin; k++) if (S.lin[k].tipo == L_ITEM) n++;
    klog("[GUI] inicio busca '%s': %d resultados\n", S.busca, n);
    log_lineas();
    sujar();
}

static int item_selecionado(void)
{
    if (S.col != Z_LISTA || S.sel < 0 || S.sel >= S.nlin) return -1;
    return item_de_lin(S.sel, S.gsel);
}

static bool pop_tecla(int t)
{
    if (t == TECLA_SUPER) { fechar(-1); return true; }
    if (t == TECLA_ESC || t == TECLA_ESQUERDA) { pop_fechar(); return true; }
    if (t == TECLA_BAIXO) { S.pop.sel = (S.pop.sel + 1) % S.pop.n; sujar(); }
    else if (t == TECLA_CIMA) { S.pop.sel = S.pop.sel <= 0 ? S.pop.n - 1 : S.pop.sel - 1; sujar(); }
    else if (t == '\n' || t == '\r' || t == TECLA_DIREITA) { if (S.pop.sel < 0) S.pop.sel = 0; pop_activar(S.pop.sel); }
    return true;
}

bool inicio_painel_tecla(int t)
{
    if (!S.aberto) return false;
    if (t == TECLA_SUPER) { fechar(-1); return true; }
    if (S.pop.abierto) return pop_tecla(t);
    if (t == TECLA_ESC) {
        if (S.nbusca) { S.nbusca = 0; S.busca[0] = 0; busca_mudou(); }
        else if (!moderno() && S.todos) { S.todos = false; reconstruir(); S.col = Z_LISTA; S.sel = primeira_escolhivel(0, 1); sujar(); }
        else fechar(-1);
        return true;
    }
    if (t == TECLA_BAIXO) mover(1);
    else if (t == TECLA_CIMA) mover(-1);
    else if (t == TECLA_HOME) { if (S.col == Z_LISTA) { S.sel = primeira_escolhivel(0, 1); ver_lin(S.sel); sujar(); } }
    else if (t == TECLA_END) { if (S.col == Z_LISTA) { S.sel = primeira_escolhivel(S.nlin - 1, -1); ver_lin(S.sel); sujar(); } }
    else if (t == TECLA_PGDN) { for (int i = 0; i < 8; i++) mover(1); }
    else if (t == TECLA_PGUP) { for (int i = 0; i < 8; i++) mover(-1); }
    else if (t == TECLA_DELETE) {   /* quitar de Inicio el anclado seleccionado */
        int i = item_selecionado();
        if (i >= 0 && eh_programa(i) && anclado(i) && S.lin[S.sel].tipo == L_GRID) { idatos_fijar(it(i)->proc, false); reconstruir(); S.sel = primeira_escolhivel(0, 1); sujar(); }
    }
    else if (t == TECLA_F10) {   /* el menú contextual del elemento con el resalte */
        int i = item_selecionado();
        if (i >= 0) pop_contexto(i, S.esq_x + 40, y_lin(S.sel) + altura_lin(&S.lin[S.sel]) - 4);
    }
    else if (t == TECLA_DIREITA) {
        int i = item_selecionado();
        if (S.col == Z_LISTA && S.sel >= 0 && S.lin[S.sel].tipo == L_GRID) {
            if (S.gsel + 1 < S.lin[S.sel].grupo) { S.gsel++; sujar(); }
            else if (S.nlugar) destacar(Z_LUGARES, 0);
        }
        else if (S.col == Z_LISTA && S.sel >= 0 && (S.lin[S.sel].tipo == L_TODOS)) ativar_lin(S.sel, 0);
        else if (S.col == Z_LISTA && i >= 0 && eh_programa(i) && n_recientes_de(it(i)->proc)) pop_recientes(i, S.esq_x + S.esq_l - 6, y_lin(S.sel), false);
        else if (S.col == Z_LISTA) { if (S.nlugar) destacar(Z_LUGARES, 0); }
        else if (S.col == Z_LUGARES) { if (S.nenergia) destacar(Z_ENERGIA, 0); }
    }
    else if (t == TECLA_ESQUERDA) {
        if (S.col == Z_ENERGIA) destacar(Z_LUGARES, S.nlugar ? 0 : -1);
        else if (S.col == Z_CUENTA) destacar(Z_LISTA, primeira_escolhivel(0, 1));
        else if (S.col == Z_LUGARES) destacar(Z_LISTA, primeira_escolhivel(0, 1));
        else if (S.sel >= 0 && S.lin[S.sel].tipo == L_GRID && S.gsel > 0) { S.gsel--; sujar(); }
        else if (S.sel >= 0 && S.lin[S.sel].tipo == L_CAB && arvore() && S.expandido[S.lin[S.sel].grupo]) ativar_lin(S.sel, 0);
    }
    else if (t == '\t') {   /* Tab: lista, lugares, apagado y cuenta */
        static const int orden[4] = { Z_LISTA, Z_LUGARES, Z_ENERGIA, Z_CUENTA };
        int z = S.col;
        for (int tr = 0; tr < 4; tr++) {
            int i = 0;
            while (i < 4 && orden[i] != z) i++;
            z = orden[(i + 1) % 4];
            if (z == Z_LUGARES && !S.nlugar) continue;
            if (z == Z_ENERGIA && !S.nenergia) continue;
            if (z == Z_CUENTA && !S.ncuenta) continue;
            break;
        }
        destacar(z, z == Z_LISTA ? primeira_escolhivel(0, 1) : 0);
    }
    else if (t == '\n' || t == '\r') {
        if (S.col == Z_LISTA && S.sel >= 0) ativar_lin(S.sel, S.gsel);
        else if (S.col == Z_LUGARES && S.sel >= 0 && S.sel < S.nlugar) fechar(it(S.lugar[S.sel])->acao);
        else if (S.col == Z_ENERGIA) pop_botao(true);
        else if (S.col == Z_CUENTA) pop_botao(false);
    }
    else if (t == '\b' || t == 127) {
        if (S.nbusca) { S.busca[--S.nbusca] = 0; busca_mudou(); }
    }
    else if (t >= 32 && t < 256 && t != 127) {   /* escribir busca al momento */
        if (S.nbusca < BUSCA_MAX) { S.busca[S.nbusca++] = (char)t; S.busca[S.nbusca] = 0; busca_mudou(); }
    }
    return true;   /* el panel es modal: las otras teclas mueren */
}

/* ------------------------------------------------------------ dibujo */

/* Mezcla el color con lo que hay debajo: alfa de 0 a 255 (255 = solo el color). */
static void retangulo_alfa(superficie_t *t, int x, int y, int l, int a, uint32_t cor, int alfa)
{
    int x0 = x < t->cx0 ? t->cx0 : x, y0 = y < t->cy0 ? t->cy0 : y;
    int x1 = x + l > t->cx1 ? t->cx1 : x + l, y1 = y + a > t->cy1 ? t->cy1 : y + a;
    if (x0 >= x1) return;
    uint32_t cr = (cor >> 16) & 255, cg = (cor >> 8) & 255, cb = cor & 255;
    for (int j = y0; j < y1; j++) {
        uint32_t *p = t->px + j * t->larg;
        for (int i = x0; i < x1; i++) {
            uint32_t v = p[i], r = (v >> 16) & 255, g = (v >> 8) & 255, b = v & 255;
            r = (cr * (uint32_t)alfa + r * (uint32_t)(255 - alfa)) / 255;
            g = (cg * (uint32_t)alfa + g * (uint32_t)(255 - alfa)) / 255;
            b = (cb * (uint32_t)alfa + b * (uint32_t)(255 - alfa)) / 255;
            p[i] = r << 16 | g << 8 | b;
        }
    }
}

static uint32_t entre(uint32_t a, uint32_t b, int k, int n)   /* de a a b, k de n */
{
    uint32_t r = 0;
    for (int s = 0; s <= 16; s += 8) {
        int ca = (int)((a >> s) & 255), cb = (int)((b >> s) & 255);
        r |= (uint32_t)(ca + (cb - ca) * k / (n > 0 ? n : 1)) << s;
    }
    return r;
}

static void degradado(superficie_t *t, int x, int y, int l, int a, uint32_t cima, uint32_t baixo)
{
    for (int j = 0; j < a; j++) sup_retangulo(t, x, y + j, l, 1, entre(cima, baixo, j, a - 1));
}

static void texto_cabe(char *dst, int max, const char *src, int px)
{
    int cabe = px / 8;
    if (cabe >= max) cabe = max - 1;
    if (cabe < 0) cabe = 0;
    int n = 0;
    while (src[n] && n < cabe) { dst[n] = src[n]; n++; }
    dst[n] = 0;
    if (src[n] && n >= 3) dst[n - 1] = dst[n - 2] = '.';
}

static superficie_t recortada(superficie_t *t, int x, int y, int l, int a)
{
    superficie_t c = *t;
    if (x > c.cx0) c.cx0 = x;
    if (y > c.cy0) c.cy0 = y;
    if (x + l < c.cx1) c.cx1 = x + l;
    if (y + a < c.cy1) c.cy1 = y + a;
    return c;
}

/* Un icono de 16 (los de 32 se reducen) o grande de 32: los de 32 en su tamaño, los de 16 al doble (cuadrados exactos,
 * sin suavizar: nítidos). */
static void icone(superficie_t *t, int x, int y, const desenho_t *d, int tam)
{
    if (!d) return;
    if (tam <= 16) { sup_desenho_metade(t, x, y, d); return; }
    if (d->largura <= 16) sup_desenho(t, x, y, d, 2);
    else if (d->largura <= 32) sup_desenho(t, x, y, d, 1);
    else sup_desenho_metade(t, x + 8, y + 8, d);
}

static void seta_dir(superficie_t *t, int x, int y, uint32_t cor)
{
    for (int k = 0; k < 4; k++) sup_retangulo(t, x + k, y + k, 1, 7 - 2 * k, cor);
}
static void seta_cima(superficie_t *t, int x, int y, uint32_t cor)
{
    for (int k = 0; k < 4; k++) sup_retangulo(t, x + k, y + 3 - k, 7 - 2 * k, 1, cor);
}
static void seta_baixo(superficie_t *t, int x, int y, uint32_t cor)
{
    for (int k = 0; k < 4; k++) sup_retangulo(t, x + k, y + k, 7 - 2 * k, 1, cor);
}

typedef struct { uint32_t fundo_esq, texto_esq, cab_texto, sel_fundo, sel_texto, fundo_dir, texto_dir, dir_sel, dir_sel_texto, acento; } cores_t;

static void cores(cores_t *c)
{
    uint32_t ac = aparencia_acento();   /* el del sistema (también el automático de D483): la selección y las cabeceras lo siguen */
    if (!moderno()) {
        *c = (cores_t){ 0xFFFFFF, 0x1E2328, aparencia_escurecer(ac, 15), ac, 0xFFFFFF, esq_mix(0xFFFFFF, ac, 14), 0x0F2A5C, ac, 0xFFFFFF, ac };
    } else {
        *c = (cores_t){ 0xF2F6FA, 0x1E2328, esq_mix(0x4A5A6A, ac, 35), aparencia_clarear(ac, 62), 0x0A1A30, 0x0C1624, 0xE8EEF4, ac, 0xFFFFFF, ac };
    }
    const esquema_t *q = esquema();   /* D428: con un esquema propio, el menú Inicio toma sus colores */
    c->acento = ac;
    if (q->barra_propia) {
        c->fundo_esq = q->menu_fundo; c->texto_esq = q->menu_texto; c->cab_texto = q->menu_atalho;
        c->sel_fundo = q->menu_sel; c->sel_texto = q->menu_sel_texto;
        c->fundo_dir = moderno() ? q->barra : esq_mix(q->menu_fundo, q->menu_texto, 10);
        c->texto_dir = moderno() ? q->barra_texto : q->menu_texto;
        c->dir_sel = q->menu_sel; c->dir_sel_texto = q->menu_sel_texto;
    }
}

static const char *titulo_de(int id)
{
    switch (id) {
    case TT_ANCLADOS: return _("Anclados");
    case TT_USADOS: return _("Más usados");
    case TT_PROGS: return _("Programas");
    case TT_AJUSTES: return _("Configuración");
    case TT_DOCS: return _("Documentos");
    case TT_ACCIONES: return _("Acciones");
    case TT_AYUDA_ANCLAR: return _("Anclar: clic derecho");
    default: return "";
    }
}

static void desenhar_lista(superficie_t *t, const cores_t *c)
{
    superficie_t cl = recortada(t, S.esq_x, S.esq_y, S.esq_l, S.esq_a);
    int y = S.esq_y - S.rolo;
    int isz = S.p.iconos_grandes ? 32 : 16;
    for (int k = 0; k < S.nlin; k++) {
        linha_t *l = &S.lin[k];
        int h = altura_lin(l);
        if (lin_inteira(y, h)) {
            bool sel = S.col == Z_LISTA && S.sel == k;
            char tx[64];
            if (l->tipo == L_SEP) {
                sup_retangulo(&cl, S.esq_x + 10, y + LIN_SEP / 2, S.esq_l - 20, 1, moderno() ? 0xC0C8D0 : 0xD0D8E4);
            } else if (l->tipo == L_TIT) {
                if (l->grupo >= 33) {   /* la cabecera de una letra */
                    char b[2] = { (char)l->grupo, 0 };
                    sup_retangulo(&cl, S.esq_x + 8, y + 2, 24, LIN_TIT - 4, esq_mix(c->fundo_esq, c->acento, 18));
                    sup_texto(&cl, S.esq_x + 16, y + (h - 16) / 2, b, c->cab_texto);
                    sup_texto(&cl, S.esq_x + 17, y + (h - 16) / 2, b, c->cab_texto);
                } else {
                    bool ayuda = l->grupo == TT_AYUDA_ANCLAR;
                    texto_cabe(tx, sizeof tx, titulo_de(l->grupo), S.esq_l - 24);
                    sup_texto(&cl, S.esq_x + 10, y + (h - 16) / 2, tx, ayuda ? 0x7A8696 : c->cab_texto);
                    if (!ayuda) {
                        sup_texto(&cl, S.esq_x + 11, y + (h - 16) / 2, tx, c->cab_texto);
                        sup_retangulo(&cl, S.esq_x + 16 + texto_largura(tx), y + h / 2, S.esq_l - 32 - texto_largura(tx), 1, moderno() ? 0xD0D8E0 : 0xD0D8E4);
                    }
                }
            } else if (l->tipo == L_GRID) {
                for (int q = 0; q < l->grupo; q++) {
                    int i = S.pinv[l->item + q], cx = S.esq_x + 6 + q * CEL_L;
                    bool cs = sel && S.gsel == q;
                    if (cs) {
                        if (moderno()) { retangulo_alfa(&cl, cx, y + 1, CEL_L - 2, h - 2, c->sel_fundo, 210); sup_moldura(&cl, cx, y + 1, CEL_L - 2, h - 2, c->acento); }
                        else sup_retangulo(&cl, cx, y + 1, CEL_L - 2, h - 2, c->sel_fundo);
                    }
                    icone(&cl, cx + (CEL_L - 2 - 32) / 2, y + 4, it(i)->icone, 32);
                    texto_cabe(tx, sizeof tx, it(i)->texto, CEL_L);
                    sup_texto(&cl, cx + (CEL_L - 2 - texto_largura(tx)) / 2, y + 40, tx, cs ? c->sel_texto : c->texto_esq);
                }
            } else if (l->tipo == L_ITEM) {
                if (sel) {
                    if (moderno()) { retangulo_alfa(&cl, S.esq_x + 3, y + 1, S.esq_l - 6, h - 2, c->sel_fundo, 210); sup_moldura(&cl, S.esq_x + 3, y + 1, S.esq_l - 6, h - 2, c->acento); }
                    else sup_retangulo(&cl, S.esq_x + 2, y, S.esq_l - 4, h, c->sel_fundo);
                }
                bool sub = l->grupo >= 0 && !S.nbusca && (arvore() || (moderno() && !S.alfa));
                int ix = S.esq_x + (sub ? 22 : 8);
                const inicio_item_t *q = it(l->item);
                icone(&cl, ix, y + (h - isz) / 2, q->icone, isz);
                int fin = S.esq_x + S.esq_l - 6;
                bool rec = eh_programa(l->item) && n_recientes_de(q->proc);
                if (rec) fin -= 14;
                texto_cabe(tx, sizeof tx, q->texto, fin - (ix + isz + 6));
                sup_texto(&cl, ix + isz + 6, y + (h - 16) / 2, tx, sel ? c->sel_texto : c->texto_esq);
                if (rec) seta_dir(&cl, S.esq_x + S.esq_l - 18, y + (h - 7) / 2, sel ? c->sel_texto : 0x6A7A8A);
                if (S.nbusca && q->grupo == IG_DOC) {   /* de qué programa viene */
                    int pi = item_por_proc(q->proc);
                    if (pi >= 0) { texto_cabe(tx, sizeof tx, it(pi)->texto, 80); sup_texto(&cl, S.esq_x + S.esq_l - 14 - texto_largura(tx), y + (h - 16) / 2, tx, sel ? c->sel_texto : 0x7A8696); }
                }
            } else if (l->tipo == L_CAB) {
                if (!arvore()) {   /* grupo fijo: solo una cabecera */
                    texto_cabe(tx, sizeof tx, S.p.grupos[l->grupo], S.esq_l - 24);
                    sup_texto(&cl, S.esq_x + 10, y + (h - 16) / 2, tx, c->cab_texto);
                    sup_texto(&cl, S.esq_x + 11, y + (h - 16) / 2, tx, c->cab_texto);
                    sup_retangulo(&cl, S.esq_x + 16 + texto_largura(tx), y + h / 2, S.esq_l - 32 - texto_largura(tx), 1, 0xD0D8E0);
                } else {
                    if (sel) sup_retangulo(&cl, S.esq_x + 2, y, S.esq_l - 4, h, c->sel_fundo);
                    uint32_t cor = sel ? c->sel_texto : c->texto_esq;
                    if (S.expandido[l->grupo]) seta_baixo(&cl, S.esq_x + 8, y + (h - 4) / 2, cor);
                    else seta_dir(&cl, S.esq_x + 10, y + (h - 7) / 2, cor);
                    texto_cabe(tx, sizeof tx, S.p.grupos[l->grupo], S.esq_l - 40);
                    sup_texto(&cl, S.esq_x + 22, y + (h - 16) / 2, tx, cor);
                    sup_texto(&cl, S.esq_x + 23, y + (h - 16) / 2, tx, cor);
                }
            } else if (l->tipo == L_TODOS || l->tipo == L_ATRAS) {
                uint32_t cor = sel ? c->sel_texto : c->texto_esq;
                if (sel) sup_retangulo(&cl, S.esq_x + 2, y, S.esq_l - 4, h, c->sel_fundo);
                sup_retangulo(&cl, S.esq_x + 10, y, S.esq_l - 20, 1, 0xD0D8E4);
                const char *r = l->tipo == L_TODOS ? _("Todos los programas") : _("Atrás");
                if (l->tipo == L_TODOS) {
                    sup_texto(&cl, S.esq_x + 12, y + (h - 16) / 2, r, cor);
                    sup_texto(&cl, S.esq_x + 13, y + (h - 16) / 2, r, cor);
                    seta_dir(&cl, S.esq_x + S.esq_l - 22, y + (h - 7) / 2, sel ? c->sel_texto : c->acento);
                } else {
                    seta_dir(&cl, S.esq_x + 12, y + (h - 7) / 2, sel ? c->sel_texto : c->acento);
                    sup_texto(&cl, S.esq_x + 26, y + (h - 16) / 2, r, cor);
                    sup_texto(&cl, S.esq_x + 27, y + (h - 16) / 2, r, cor);
                }
            } else if (l->tipo == L_VISTA) {
                uint32_t cor = sel ? c->sel_texto : c->texto_esq;
                if (sel) { if (moderno()) retangulo_alfa(&cl, S.esq_x + 3, y + 1, S.esq_l - 6, h - 2, c->sel_fundo, 210); else sup_retangulo(&cl, S.esq_x + 2, y, S.esq_l - 4, h, c->sel_fundo); }
                const char *r = _("Todos los programas"), *m = S.alfa ? _("A-Z") : _("Por grupos");
                sup_texto(&cl, S.esq_x + 12, y + (h - 16) / 2, r, cor);
                sup_texto(&cl, S.esq_x + 13, y + (h - 16) / 2, r, cor);
                int mw = texto_largura(m) + 12;
                sup_retangulo(&cl, S.esq_x + S.esq_l - 16 - mw, y + 4, mw, h - 8, esq_mix(c->fundo_esq, c->acento, sel ? 60 : 22));
                sup_texto(&cl, S.esq_x + S.esq_l - 10 - mw, y + (h - 16) / 2, m, sel ? c->sel_texto : c->cab_texto);
            } else if (l->tipo == L_VACIO) {
                sup_texto(&cl, S.esq_x + 10, y + (h - 16) / 2, _("Sin resultados"), 0x6A737C);
            }
        }
        y += h;
    }
    /* si la lista no cabe: una barra de desplazamiento y flechitas arriba y abajo que dicen que hay más */
    if (S.alt_total > S.esq_a) {
        int th = S.esq_a * S.esq_a / S.alt_total;
        if (th < 16) th = 16;
        int ty = S.esq_y + (S.esq_a - th) * S.rolo / (S.alt_total - S.esq_a);
        if (ty + th > S.esq_y + S.esq_a) ty = S.esq_y + S.esq_a - th;
        sup_retangulo(t, S.esq_x + S.esq_l - 5, S.esq_y, 3, S.esq_a, moderno() ? 0xDCE4EC : 0xE4ECF8);
        sup_retangulo(t, S.esq_x + S.esq_l - 5, ty, 3, th, moderno() ? 0x6A84A0 : 0x7C9CCC);
        if (S.rolo > 0) seta_cima(t, S.esq_x + S.esq_l - 20, S.esq_y + 4, 0x4A6080);
        if (S.rolo < rolo_max()) seta_baixo(t, S.esq_x + S.esq_l - 20, S.esq_y + S.esq_a - 8, 0x4A6080);
    }
}

static void desenhar_lugares(superficie_t *t, const cores_t *c)
{
    int y = lugar_y0();
    int fim = moderno() ? S.y + S.a - BARRA_INF : S.dir_y + S.dir_a;
    for (int k = 0; k < S.nlugar; k++, y += LIN_LUGAR) {
        if (y + LIN_LUGAR > fim) break;
        const inicio_item_t *q = it(S.lugar[k]);
        bool sel = S.col == Z_LUGARES && S.sel == k;
        if (sel) {
            if (moderno()) { retangulo_alfa(t, S.dir_x + 4, y, S.dir_l - 8, LIN_LUGAR - 2, c->dir_sel, 210); sup_moldura(t, S.dir_x + 4, y, S.dir_l - 8, LIN_LUGAR - 2, 0x9CB8EC); }
            else sup_retangulo(t, S.dir_x + 2, y, S.dir_l - 4, LIN_LUGAR - 2, c->dir_sel);
        }
        char tx[64];
        int tx0 = S.dir_x + 12 + 22;
        icone(t, S.dir_x + 12, y + (LIN_LUGAR - 2 - 16) / 2, q->icone, 16);
        texto_cabe(tx, sizeof tx, q->texto, S.dir_x + S.dir_l - 6 - tx0);
        uint32_t cor = sel ? c->dir_sel_texto : c->texto_dir;
        sup_texto(t, tx0, y + (LIN_LUGAR - 2 - 16) / 2, tx, cor);
        if (!moderno()) sup_texto(t, tx0 + 1, y + (LIN_LUGAR - 2 - 16) / 2, tx, cor);   /* negrita, como en los menús de dos columnas */
    }
}

/* El icono del botón de apagado, de 16x16, dibujado con rectángulos (arte propio): círculo abierto con una raya. */
static void ico_apagar(superficie_t *t, int x, int y, uint32_t c)
{
    sup_retangulo(t, x + 7, y, 2, 8, c);
    sup_retangulo(t, x + 3, y + 2, 2, 1, c); sup_retangulo(t, x + 2, y + 3, 1, 2, c); sup_retangulo(t, x + 1, y + 5, 2, 6, c);
    sup_retangulo(t, x + 2, y + 11, 1, 2, c); sup_retangulo(t, x + 3, y + 13, 2, 1, c); sup_retangulo(t, x + 5, y + 14, 6, 2, c);
    sup_retangulo(t, x + 11, y + 13, 2, 1, c); sup_retangulo(t, x + 13, y + 11, 1, 2, c); sup_retangulo(t, x + 13, y + 5, 2, 6, c);
    sup_retangulo(t, x + 13, y + 3, 1, 2, c); sup_retangulo(t, x + 11, y + 2, 2, 1, c);
}

/* El botón de apagado: icono y flechita; con el ratón o el teclado encima se aclara. */
static void desenhar_botao(superficie_t *t, const cores_t *c, bool sel)
{
    if (!S.nenergia) return;
    uint32_t fundo = moderno() ? (sel ? esq_mix(c->acento, 0xFFFFFF, 25) : 0x2A3E58) : (sel ? esq_mix(c->acento, 0xFFFFFF, 25) : aparencia_escurecer(c->acento, 15));
    sup_retangulo(t, S.en_x, S.en_y, BOTON_W, BOTON_L, fundo);
    sup_moldura(t, S.en_x, S.en_y, BOTON_W, BOTON_L, sel ? 0xE8F0FA : moderno() ? 0x7A92B0 : 0x9CB8EC);
    ico_apagar(t, S.en_x + 6, S.en_y + (BOTON_L - 16) / 2, 0xFFFFFF);
    seta_baixo(t, S.en_x + BOTON_W - 14, S.en_y + (BOTON_L - 4) / 2, 0xFFFFFF);
}

/* Una etiqueta amarilla (como la de los botones de la barra). */
static void dica(superficie_t *t, int bx, int bl, int y, const char *o)
{
    char tx[48];
    int n = 0;
    while (o[n] && n < (int)sizeof tx - 1) { tx[n] = o[n]; n++; }
    while (n > 0 && o[n - 1] == '.') n--;
    tx[n] = 0;
    int w = texto_largura(tx) + 12, x = bx + bl - w;
    if (x < S.x + 4) x = S.x + 4;
    sup_retangulo(t, x, y, w, 20, 0xFFFFE0);
    sup_moldura(t, x, y, w, 20, 0x404040);
    sup_texto(t, x + 6, y + 2, tx, 0x101010);
}

/* Una lupa de 14x14: el buscador. */
static void lupa(superficie_t *t, int x, int y, uint32_t cor)
{
    sup_moldura(t, x + 1, y, 8, 8, cor);
    sup_retangulo(t, x, y + 1, 1, 6, cor); sup_retangulo(t, x + 9, y + 1, 1, 6, cor);
    sup_retangulo(t, x + 2, y + 8, 6, 1, cor);
    for (int k = 0; k < 4; k++) sup_retangulo(t, x + 8 + k, y + 8 + k, 2, 2, cor);
}

static void desenhar_busca(superficie_t *t)
{
    sup_retangulo(t, S.busca_x, S.busca_y, S.busca_l, S.busca_a, 0xFFFFFF);
    sup_moldura(t, S.busca_x, S.busca_y, S.busca_l, S.busca_a, 0x7A8EA8);
    lupa(t, S.busca_x + S.busca_l - 20, S.busca_y + 5, 0x5A6A7A);
    char b[40];
    if (S.nbusca) {
        texto_cabe(b, sizeof b, S.busca, S.busca_l - 34);
        sup_texto(t, S.busca_x + 6, S.busca_y + 4, b, 0x1E2328);
        sup_retangulo(t, S.busca_x + 6 + texto_largura(b), S.busca_y + 4, 1, 16, 0x1E2328);
    } else {
        texto_cabe(b, sizeof b, _("Buscar en el equipo"), S.busca_l - 34);
        sup_texto(t, S.busca_x + 6, S.busca_y + 4, b, 0x7A8696);
    }
}

/* El botón de la cuenta: la imagen (el sagui) y el nombre; en «Dos columnas» es la cabecera. */
static void desenhar_cuenta(superficie_t *t, const cores_t *c)
{
    bool sel = S.col == Z_CUENTA;
    char nm[40];
    if (moderno()) {
        uint32_t fundo = sel ? esq_mix(0x1A2A44, c->acento, 45) : 0x142238;
        sup_retangulo(t, S.cta_x, S.cta_y, S.cta_l, S.cta_a, fundo);
        sup_moldura(t, S.cta_x, S.cta_y, S.cta_l, S.cta_a, sel ? 0xE8F0FA : 0x4A6080);
        sup_retangulo(t, S.cta_x + 5, S.cta_y + 5, 34, 34, 0xF2F2F2);
        sup_desenho(t, S.cta_x + 6, S.cta_y + 6, &arte_sagui, 1);
        texto_cabe(nm, sizeof nm, S.p.usuario ? S.p.usuario : "", S.cta_l - 70);
        sup_texto(t, S.cta_x + 46, S.cta_y + 14, nm, c->texto_dir);
        seta_baixo(t, S.cta_x + S.cta_l - 16, S.cta_y + (S.cta_a - 4) / 2, c->texto_dir);
    } else {
        if (sel) retangulo_alfa(t, S.cta_x, S.cta_y, S.cta_l, S.cta_a, 0xFFFFFF, 60);
        sup_retangulo(t, S.cta_x + 4, S.cta_y + 4, 38, 38, 0xF2F2F2);
        sup_moldura(t, S.cta_x + 4, S.cta_y + 4, 38, 38, 0xFFFFFF);
        sup_desenho(t, S.cta_x + 7, S.cta_y + 7, &arte_sagui, 1);
        texto_cabe(nm, sizeof nm, S.p.usuario ? S.p.usuario : "", S.cta_l - 90);
        sup_texto(t, S.cta_x + 54, S.cta_y + 15, nm, 0xFFFFFF);
        sup_texto(t, S.cta_x + 55, S.cta_y + 15, nm, 0xFFFFFF);
        seta_baixo(t, S.cta_x + 60 + texto_largura(nm), S.cta_y + 20, 0xFFFFFF);
    }
}

static void desenhar_pop(superficie_t *t, const cores_t *c)
{
    if (!S.pop.abierto) return;
    retangulo_alfa(t, S.pop.x + 3, S.pop.y + 3, S.pop.l, S.pop.a, 0x000000, 90);
    sup_retangulo(t, S.pop.x, S.pop.y, S.pop.l, S.pop.a, 0xF6F8FB);
    sup_moldura(t, S.pop.x, S.pop.y, S.pop.l, S.pop.a, 0x6A7A90);
    for (int k = 0; k < S.pop.n; k++) {
        int y = S.pop.y + 3 + k * LIN_POP;
        bool sel = S.pop.sel == k;
        if (sel) sup_retangulo(t, S.pop.x + 2, y, S.pop.l - 4, LIN_POP, c->acento);
        char tx[64];
        texto_cabe(tx, sizeof tx, S.pop.it[k].texto, S.pop.l - 28);
        sup_texto(t, S.pop.x + 12, y + (LIN_POP - 16) / 2, tx, sel ? 0xFFFFFF : 0x1E2328);
        if (S.pop.it[k].val <= -2) seta_dir(t, S.pop.x + S.pop.l - 14, y + (LIN_POP - 7) / 2, sel ? 0xFFFFFF : 0x4A5A6A);
    }
}

static void desenhar_tudo(superficie_t *t)
{
    cores_t c;
    cores(&c);
    /* sombra (mezcla con lo de debajo) */
    retangulo_alfa(t, S.x + S.l, S.y + SOMBRA, SOMBRA, S.a, 0x000000, 110);
    retangulo_alfa(t, S.x + SOMBRA, S.y + S.a, S.l - SOMBRA, SOMBRA, 0x000000, 110);
    if (!moderno()) {
        sup_retangulo(t, S.x, S.y, S.l, S.a, c.fundo_esq);
        /* cabecera con degradado, la cuenta y su imagen (el sagui) y el buscador */
        degradado(t, S.x, S.y, S.l, S.cab_a, esquema()->barra_propia ? esquema()->inicio_a : aparencia_clarear(c.acento, 12), esquema()->barra_propia ? esquema()->inicio_b : aparencia_escurecer(c.acento, 28));
        desenhar_cuenta(t, &c);
        desenhar_busca(t);
        sup_retangulo(t, S.x, S.y + S.cab_a - 2, S.l, 2, 0xE8A030);   /* el filete de color bajo la cabecera */
        sup_retangulo(t, S.dir_x, S.dir_y, S.dir_l + 1, S.dir_a, c.fundo_dir);
        sup_retangulo(t, S.dir_x - 1, S.dir_y, 1, S.dir_a, aparencia_clarear(c.acento, 55));
        desenhar_lista(t, &c);
        desenhar_lugares(t, &c);
        degradado(t, S.x, S.y + S.a - S.rod_a, S.l, S.rod_a, esquema()->barra_propia ? esquema()->inicio_b : aparencia_escurecer(c.acento, 28), esquema()->barra_propia ? esquema()->inicio_a : aparencia_clarear(c.acento, 12));
        desenhar_botao(t, &c, S.col == Z_ENERGIA);
        sup_moldura(t, S.x, S.y, S.l, S.a, esquema()->barra_propia ? esquema()->inicio_b : aparencia_escurecer(c.acento, 40));
    } else {
        if (S.p.translucido && cristal_transparente()) {   /* D662: con el estilo «Cristal», lo de debajo además desenfocado */
            cristal_tinte_t ct = { esquema()->barra_propia ? esq_mix(esquema()->barra, 0, 20) : 0x0A1C34, 190, 48, 0 };
            cristal_pintar(t, CRISTAL_HUECO_INICIO, 0x1A1C10u, S.x, S.y, S.l, S.a, janelas_qtd_ordem(), &ct);
        } else if (S.p.translucido) {
            retangulo_alfa(t, S.x, S.y, S.l, S.a, esquema()->barra_propia ? esq_mix(esquema()->barra, 0, 20) : 0x0A1C34, 205);   /* cristal: lo de debajo se transparenta */
            retangulo_alfa(t, S.x, S.y, S.l, S.a / 3, esquema()->barra_propia ? 0x6A9AD0 : aparencia_clarear(c.acento, 35), 40);
        } else {
            degradado(t, S.x, S.y, S.l, S.a, esquema()->barra_propia ? esquema()->barra : 0x1E3250, esquema()->barra_propia ? esq_mix(esquema()->barra, 0, 55) : 0x060C16);
        }
        /* la lista, sobre un fondo claro */
        retangulo_alfa(t, S.esq_x, S.esq_y, S.esq_l, S.esq_a, c.fundo_esq, S.p.translucido ? 236 : 255);
        desenhar_lista(t, &c);
        desenhar_busca(t);
        desenhar_cuenta(t, &c);
        desenhar_lugares(t, &c);
        sup_retangulo(t, S.dir_x + 8, S.y + S.a - BARRA_INF, S.dir_l - 16, 1, 0x4A6080);   /* separa el botón de apagado de los lugares */
        desenhar_botao(t, &c, S.col == Z_ENERGIA);
        sup_moldura(t, S.x, S.y, S.l, S.a, 0x8AA8D0);
    }
    if (S.col == Z_ENERGIA && S.nenergia && !S.pop.abierto) dica(t, S.en_x, BOTON_W, S.en_y - 22, _("Apagar"));
    if (S.tip_item >= 0 && S.col == Z_LISTA && S.sel >= 0 && S.sel < S.nlin && S.lin[S.sel].tipo == L_GRID && !S.pop.abierto) {
        int y = y_lin(S.sel) + 4;
        dica(t, S.esq_x + 6 + S.gsel * CEL_L, 120, y < S.esq_y ? S.esq_y : y, it(item_de_lin(S.sel, S.gsel))->texto);
    }
    desenhar_pop(t, &c);
}

void inicio_painel_desenhar(superficie_t *t)
{
    if (!S.aberto) return;
    if (S.anim) {   /* la apertura: el panel va saliendo de la barra (de 0 a 255, con frenada) */
        uint32_t d = relogio_tiques() - S.anim_t0;
        int p = d >= ANIM_TIQUES ? 255 : (int)(d * 255 / ANIM_TIQUES);
        int e = 255 - (255 - p) * (255 - p) / 255;
        int vis = (S.a + SOMBRA) * e / 255;
        superficie_t cs = S.p.acima ? recortada(t, S.x, S.y + S.a + SOMBRA - vis, S.l + SOMBRA, vis) : recortada(t, S.x, S.y, S.l + SOMBRA, vis);
        desenhar_tudo(&cs);
        return;
    }
    desenhar_tudo(t);
}
