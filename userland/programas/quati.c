// SPDX-License-Identifier: GPL-3.0-or-later
/* quati [archivo.quati] - maquetación al estilo de Microsoft Publisher, pero sencilla (D496, v8.5.8).
 *
 * Un documento de páginas con tamaño real (A4, A5, A3, Carta, tarjeta de visita, personalizado; márgenes, sangrado) con cuadros de texto
 * (enriquecido, con columnas y enlazables: el texto que no cabe sigue en otro cuadro), imágenes (PNG, JPEG, GIF, BMP), formas, líneas,
 * WordArt y tablas; mover, redimensionar, girar, alinear, distribuir, agrupar, capas, deshacer y rehacer; guías, reglas en mm, rejilla y ajuste,
 * vista de dos páginas enfrentadas, panel de páginas y páginas maestras con número de página. Exporta a PDF con las fuentes incrustadas, texto
 * seleccionable, JPEG sin recomprimir, vectores como vectores, sangrado y marcas de corte, y combina correspondencia desde un CSV o un libro
 * de Macaco. El formato propio es `.quati` (JSON, con las imágenes incrustadas o por ruta; quati_modelo.h).
 *
 * Reutiliza la libsagui: el lienzo con zoom y asas (edvista_t) y el inspector, el deshacer genérico, el selector de color, el escritor de PDF
 * (ampliado para esto: vectores, giros, transparencia, cajas de corte), el WordArt de Pluma y Tucán, el lector JSON (json_mini, sacado de Arara) y
 * las fuentes vectoriales de la libfontes. Todo en enteros. Es portable (D459): compila con la capa userland/portable/ en Linux con SDL 2.
 *
 * Modo sin ventana (pruebas y guiones; ver quati_pdf.h):
 *   quati [--abrir f.quati | --plantilla nombre] [--imagen f] [--pdf f.pdf [--marcas] [--sangrado dmm]] [--png prefijo [--dpi n]]
 *         [--combinar datos.csv [--hoja]] [--guardar g.quati] [--info] */
#include "sagui.h"
#include "gui.h"
#include "icones.h"
#include "imagem.h"
#include "pdf_escribir.h"
#include "fontes.h"
#include "wordart.h"
#include "galeria_gui.h"
#include "quati_modelo.h"
#include "quati_texto.h"
#include "quati_dibujo.h"
#include "quati_plantillas.h"
#include "quati_pdf.h"

#define VENT_L 980
#define VENT_A 660
#define MENU_A 20
#define TB_A   34
#define FM_A   30
#define EST_A  20
#define PAN_L  136
#define INS_L  222
#define RUL    16
#define GAP_PAG 300           /* hueco entre páginas en el tablero (dmm) */
#define CASO_GUIA 4           /* píxeles de imán de las guías */

/* ------------------------------------------------------------ acciones */
enum {
    A_NUEVO = 1, A_PLANTILLA, A_ABRIR, A_GUARDAR, A_GUARDAR_COMO, A_IMAGEN, A_PDF, A_PDF_IMPRENTA, A_PNG, A_PREFLIGHT, A_PDF_COMPROBAR, A_COMBINAR, A_IMPRIMIR, A_PROPIEDADES, A_SALIR,
    A_DESHACER, A_REHACER, A_CORTAR, A_COPIAR, A_PEGAR, A_DUPLICAR, A_BORRAR, A_SELTODO,
    A_I_TEXTO, A_I_FORMA, A_I_LINEA, A_I_WORDART, A_I_TABLA, A_I_NUMPAG, A_H_SEL,
    A_FRENTE, A_ATRAS, A_AGRUPAR, A_DESAGRUPAR, A_AL_IZQ, A_AL_CEN, A_AL_DER, A_AL_ARR, A_AL_MED, A_AL_ABA, A_DIS_H, A_DIS_V, A_GIRAR90, A_ENLAZAR, A_ROMPER, A_CONTINUAR,
    A_ZOOM_MAS, A_ZOOM_MENOS, A_ZOOM_100, A_AJ_PAGINA, A_AJ_ANCHO, A_DOBLE, A_GUIAS, A_REJILLA, A_IMAN, A_LIMPIAR_GUIAS,
    A_INCRUSTAR, A_PAG_NUEVA, A_PAG_DUP, A_PAG_BORRAR, A_PAG_SUBIR, A_PAG_BAJAR, A_MAE_EDITAR, A_MAE_NUEVA, A_MAE_VOLVER, A_ACERCA,
    A_NEGRITA, A_CURSIVA, A_SUBRAYADO, A_COLOR_TEXTO, A_ALIN_IZQ, A_ALIN_CEN, A_ALIN_DER, A_ALIN_JUST,
    A_PARRAFO, A_TABULADORES, A_NIVEL_MAS, A_NIVEL_MENOS, A_EST_NUEVO, A_EST_ACTUALIZAR, A_EST_BORRAR, A_CEST_NUEVO, A_CEST_ACTUALIZAR, A_CEST_BORRAR, A_TAB_UNIR, A_TAB_SEPARAR, A_TAB_FORMATO,
    A_GAL_FORMAS, A_GAL_ICONOS, A_GAL_CLIPART,          /* Insertar > Formas, Iconos e Imágenes prediseñadas (D538) */
    A_LISTA_0 = 200, A_LISTA_9 = A_LISTA_0 + LI_N - 1                  /* A_LISTA_0 + k: viñeta o numeración k (LI_*), 0 = quitarla */
};
typedef struct { const char *txt; int acc; } mi_t;
static const mi_t M_ARCHIVO[] = {
    { N_("Nuevo...\tCtrl+N"), A_NUEVO }, { N_("Nuevo desde una plantilla..."), A_PLANTILLA }, { N_("Abrir...\tCtrl+O"), A_ABRIR }, { N_("Guardar\tCtrl+S"), A_GUARDAR },
    { N_("Guardar como..."), A_GUARDAR_COMO }, { "-", 0 }, { N_("Insertar imagen..."), A_IMAGEN }, { N_("Incrustar las imágenes al guardar"), A_INCRUSTAR }, { "-", 0 },
    { N_("Exportar a PDF..."), A_PDF }, { N_("Exportar a PDF para imprenta..."), A_PDF_IMPRENTA }, { N_("Exportar la página a PNG..."), A_PNG }, { N_("Comprobar antes de imprimir (preflight)..."), A_PREFLIGHT }, { N_("Comprobar un PDF ya escrito..."), A_PDF_COMPROBAR },
    { N_("Combinar correspondencia..."), A_COMBINAR }, { "-", 0 }, { N_("Imprimir...\tCtrl+P"), A_IMPRIMIR }, { "-", 0 },
    { N_("Propiedades del documento..."), A_PROPIEDADES }, { N_("Salir"), A_SALIR }
};
static const mi_t M_EDICION[] = {
    { N_("Deshacer\tCtrl+Z"), A_DESHACER }, { N_("Rehacer\tCtrl+Y"), A_REHACER }, { "-", 0 }, { N_("Cortar\tCtrl+X"), A_CORTAR }, { N_("Copiar\tCtrl+C"), A_COPIAR },
    { N_("Pegar\tCtrl+V"), A_PEGAR }, { N_("Duplicar\tCtrl+D"), A_DUPLICAR }, { N_("Borrar\tSupr"), A_BORRAR }, { "-", 0 }, { N_("Seleccionar todo\tCtrl+A"), A_SELTODO }
};
static const mi_t M_INSERTAR[] = {
    { N_("Cuadro de texto"), A_I_TEXTO }, { N_("Imagen..."), A_IMAGEN }, { N_("Forma"), A_I_FORMA }, { N_("Línea"), A_I_LINEA }, { N_("WordArt"), A_I_WORDART },
    { N_("Tabla"), A_I_TABLA }, { "-", 0 }, { N_("Formas..."), A_GAL_FORMAS }, { N_("Iconos..."), A_GAL_ICONOS }, { N_("Imágenes prediseñadas..."), A_GAL_CLIPART }, { "-", 0 },
    { N_("Número de página (en la maestra)"), A_I_NUMPAG }
};
static const mi_t M_FORMATO[] = {
    { N_("Párrafo..."), A_PARRAFO }, { N_("Tabuladores..."), A_TABULADORES }, { "-", 0 },
    { N_("Sin viñetas ni numeración"), A_LISTA_0 }, { N_("Viñetas: disco"), A_LISTA_0 + LI_DISCO }, { N_("Viñetas: círculo"), A_LISTA_0 + LI_CIRCULO },
    { N_("Viñetas: cuadrado"), A_LISTA_0 + LI_CUADRADO }, { N_("Viñetas: guion"), A_LISTA_0 + LI_GUION }, { N_("Viñetas: flecha"), A_LISTA_0 + LI_FLECHA },
    { N_("Numeración: 1. 2. 3."), A_LISTA_0 + LI_NUM }, { N_("Numeración: 1) 2) 3)"), A_LISTA_0 + LI_NUMPAR }, { N_("Numeración: a) b) c)"), A_LISTA_0 + LI_ALFA },
    { N_("Numeración: A. B. C."), A_LISTA_0 + LI_ALFA_M }, { N_("Numeración: i. ii. iii."), A_LISTA_0 + LI_ROMANO }, { N_("Numeración: I. II. III."), A_LISTA_0 + LI_ROMANO_M },
    { N_("Subir de nivel\tMayús+Tab"), A_NIVEL_MENOS }, { N_("Bajar de nivel\tTab"), A_NIVEL_MAS }, { "-", 0 },
    { N_("Crear estilo de párrafo desde el párrafo..."), A_EST_NUEVO }, { N_("Actualizar el estilo del párrafo (todo el documento)"), A_EST_ACTUALIZAR }, { N_("Eliminar un estilo de párrafo..."), A_EST_BORRAR }, { "-", 0 },
    { N_("Tabla: unir celdas..."), A_TAB_UNIR }, { N_("Tabla: separar celdas..."), A_TAB_SEPARAR }, { N_("Tabla: fondo y borde de una celda..."), A_TAB_FORMATO }, { "-", 0 },
    { N_("Crear estilo de carácter desde el texto..."), A_CEST_NUEVO }, { N_("Actualizar un estilo de carácter..."), A_CEST_ACTUALIZAR }, { N_("Eliminar un estilo de carácter..."), A_CEST_BORRAR }
};
static const mi_t M_ORGANIZAR[] = {
    { N_("Traer al frente"), A_FRENTE }, { N_("Enviar atrás"), A_ATRAS }, { "-", 0 }, { N_("Agrupar\tCtrl+G"), A_AGRUPAR }, { N_("Desagrupar"), A_DESAGRUPAR }, { "-", 0 },
    { N_("Alinear a la izquierda"), A_AL_IZQ }, { N_("Alinear al centro"), A_AL_CEN }, { N_("Alinear a la derecha"), A_AL_DER }, { N_("Alinear arriba"), A_AL_ARR },
    { N_("Alinear al medio"), A_AL_MED }, { N_("Alinear abajo"), A_AL_ABA }, { N_("Distribuir en horizontal"), A_DIS_H }, { N_("Distribuir en vertical"), A_DIS_V }, { "-", 0 },
    { N_("Girar 90 grados"), A_GIRAR90 }, { "-", 0 }, { N_("Enlazar con otro cuadro de texto"), A_ENLAZAR }, { N_("Romper el enlace"), A_ROMPER }, { N_("Continuar en un cuadro nuevo"), A_CONTINUAR }
};
static const mi_t M_VER[] = {
    { N_("Acercar\t+"), A_ZOOM_MAS }, { N_("Alejar\t-"), A_ZOOM_MENOS }, { N_("Tamaño real"), A_ZOOM_100 }, { N_("Ajustar la página"), A_AJ_PAGINA }, { N_("Ajustar al ancho"), A_AJ_ANCHO },
    { "-", 0 }, { N_("Dos páginas enfrentadas"), A_DOBLE }, { N_("Mostrar guías y márgenes"), A_GUIAS }, { N_("Mostrar la retícula"), A_REJILLA }, { N_("Ajuste a la retícula y a las guías"), A_IMAN },
    { N_("Quitar todas las guías"), A_LIMPIAR_GUIAS }
};
static const mi_t M_PAGINA[] = {
    { N_("Página nueva"), A_PAG_NUEVA }, { N_("Duplicar la página"), A_PAG_DUP }, { N_("Eliminar la página"), A_PAG_BORRAR }, { N_("Subir la página"), A_PAG_SUBIR },
    { N_("Bajar la página"), A_PAG_BAJAR }, { "-", 0 }, { N_("Editar la página maestra"), A_MAE_EDITAR }, { N_("Maestra nueva"), A_MAE_NUEVA }, { N_("Volver a las páginas"), A_MAE_VOLVER }
};
static const mi_t M_AYUDA[] = { { N_("Acerca de Quati"), A_ACERCA } };
static const char *const MENU_NOMBRES[8] = { N_("Archivo"), N_("Edición"), N_("Insertar"), N_("Formato"), N_("Organizar"), N_("Ver"), N_("Página"), N_("Ayuda") };
#define MENU_ITEMS(a) a, (int)(sizeof a / sizeof a[0])
static char menu_txt[8][2400];
static int  menu_acc[8][32];

/* ------------------------------------------------------------ estado */
enum { H_SEL, H_TEXTO, H_FORMA, H_LINEA, H_WORDART, H_TABLA };
enum { B_NUEVO, B_ABRIR, B_GUARDAR, B_DESH, B_REH, B_SEL, B_TEXTO, B_IMG, B_FORMA, B_LINEA, B_WORDART, B_TABLA, B_FRENTE, B_ATRAS, B_ZMENOS, B_ZMAS, B_DOBLE, B_PDF, B_N };
static const int TB_ACCION[B_N] = { A_NUEVO, A_ABRIR, A_GUARDAR, A_DESHACER, A_REHACER, A_H_SEL, A_I_TEXTO, A_IMAGEN, A_I_FORMA, A_I_LINEA, A_I_WORDART, A_I_TABLA, A_FRENTE, A_ATRAS,
                                    A_ZOOM_MENOS, A_ZOOM_MAS, A_DOBLE, A_PDF };
enum { FB_NEG, FB_CUR, FB_SUB, FB_COL, FB_IZQ, FB_CEN, FB_DER, FB_JUS, FB_VINETA, FB_NUMERO, FB_N };
static const int FB_ACCION[FB_N] = { A_NEGRITA, A_CURSIVA, A_SUBRAYADO, A_COLOR_TEXTO, A_ALIN_IZQ, A_ALIN_CEN, A_ALIN_DER, A_ALIN_JUST, A_LISTA_0 + LI_DISCO, A_LISTA_0 + LI_NUM };

static jan_t *jn;
static barra_menu_t menu;
static mbotao_t tb[B_N], fb[FB_N];
static edvista_t vs;
static inspetor_t ins;
static ins_prop_t props[44];
static int prop_id[44];
static barra_estado_t est;
static combo_fuentes_t cfam;
static combo_t cb_tam, cb_inter, cb_estilo;
static pilha_desfazer_t pilha;
static snap_t *ult;
static int cur;                         /* página mostrada (o maestra, en modo maestra) */
static bool en_maestra;
static int herr = H_SEL, forma_sel = F_RECT, enlazando;
static bool cargando_ins, salir_pedido, mostrar_guias = true, mostrar_rejilla;
static char aviso[110];
static int pan_scroll;                  /* desplazamiento del panel de páginas (px) */
/* edición de texto */
static int ed_id, ed_cur, ed_anc, ed_pend = -1, ed_x_pref = -1;
/* gestos */
static bool g_activa, g_cambio;
static int g_x[MAXC], g_y[MAXC], g_l[MAXC], g_a[MAXC];
static int guia_arr, guia_idx = -1, guia_val;      /* guía que se arrastra: 1 vertical, 2 horizontal */
static bool herr_arr; static int herr_x0, herr_y0, herr_x1, herr_y1;   /* herramienta de dibujo: arrastre en el mundo */
static cuadro_t clip[MAXC];
static int clip_n, clip_veces;
static struct { char *t; uint8_t *s; int n, alin, inter; par_t *par; int npar; } clip_his[MAXC];     /* el texto de los cuadros copiados (las historias pueden desaparecer del documento) */
static estilo_t clip_est[MAXEST];
static int clip_nest;
static uint32_t col_relleno_def = 0xFFCFE2F3, col_linea_def = 0xFF1F4E79;
static const char *const SIZES[] = { "6", "7", "8", "9", "10", "11", "12", "14", "16", "18", "20", "24", "28", "32", "36", "48", "60", "72", "96", "120" };
static const char *const INTERS[] = { "100%", "115%", "130%", "150%", "200%" };
static const char *const ALINS[] = { N_("Izquierda"), N_("Centro"), N_("Derecha"), N_("Justificado") };
static const char *const LISTAS[LI_N] = { N_("Ninguna"), N_("Disco"), N_("Círculo"), N_("Cuadrado"), N_("Guion"), N_("Flecha"), N_("1. 2. 3."), N_("1) 2) 3)"), N_("a) b) c)"), N_("A. B. C."), N_("i. ii. iii."), N_("I. II. III.") };
static const char *pest_nombres[MAXPEST + 1], *cest_nombres[MAXCEST + 1];
static void est_nombres_cargar(void)
{
    pest_nombres[0] = N_("(ninguno)"); cest_nombres[0] = N_("(ninguno)");
    if (cb_estilo.itens != pest_nombres + 1 || cb_estilo.qtd != D.npest) { int x = cb_estilo.x ? cb_estilo.x : 672, y = cb_estilo.y; combo_iniciar(&cb_estilo, x, y, 150, pest_nombres + 1, D.npest, false, 7413); }
    for (int i = 0; i < D.npest; i++) pest_nombres[i + 1] = D.pest[i].nombre;
    for (int i = 0; i < D.ncest; i++) cest_nombres[i + 1] = D.cest[i].nombre;
}
static const char *const AJUSTES[] = { N_("Rellenar"), N_("Ajustar"), N_("Estirar") };
static const char *const DASHES[] = { N_("Continua"), N_("Rayas"), N_("Puntos") };
static const char *const FORMAS[] = { N_("Rectángulo"), N_("Rectángulo redondeado"), N_("Elipse"), N_("Triángulo"), N_("Rombo"), N_("Estrella"), N_("Flecha") };

static void redibujar(void);
static void cargar_inspetor(void);
static void sync_sel(void);
static void dizer(const char *t) { copia_texto(aviso, t, sizeof aviso); }

/* ------------------------------------------------------------ geometría del tablero */
static int n_vista(void) { return en_maestra ? 1 : D.npag; }
static pagina_t *PG(int k) { return en_maestra ? &D.mae[k] : &D.pag[k]; }
static pagina_t *P(void) { return PG(cur); }
/* Esquina de la página k en el mundo (dmm). Con dos páginas, la primera va sola a la derecha y las demás van por pares. */
static void pag_pos(int k, int *x, int *y)
{
    if (en_maestra) { *x = 0; *y = 0; return; }
    if (!D.doble) { *x = 0; *y = k * (D.alto + GAP_PAG); return; }
    int s = (k + 1) / 2;
    *x = (k % 2 == 0) ? D.ancho : 0;
    *y = s * (D.alto + GAP_PAG);
}
static int pag_en(int wx, int wy)                       /* página bajo un punto del mundo, o -1 */
{
    for (int k = 0; k < n_vista(); k++) {
        int px, py;
        pag_pos(k, &px, &py);
        if (wx >= px && wy >= py && wx < px + D.ancho && wy < py + D.alto) return k;
    }
    return -1;
}

/* ------------------------------------------------------------ selección */
static int n_sel(void) { int n = 0; pagina_t *p = P(); for (int i = 0; i < p->n; i++) if (p->c[i].sel) n++; return n; }
static void sel_limpiar(void)
{
    for (int k = 0; k < D.npag; k++) for (int i = 0; i < D.pag[k].n; i++) D.pag[k].c[i].sel = false;
    for (int k = 0; k < D.nmae; k++) for (int i = 0; i < D.mae[k].n; i++) D.mae[k].c[i].sel = false;
}
static cuadro_t *sel_primero(void) { pagina_t *p = P(); for (int i = 0; i < p->n; i++) if (p->c[i].sel) return &p->c[i]; return NULL; }
/* Caja de lo seleccionado en el mundo; con un solo cuadro, la suya y su giro. */
static bool sel_caja(int *x, int *y, int *l, int *a, int *rot)
{
    pagina_t *p = P();
    int px, py;
    pag_pos(cur, &px, &py);
    bool hay = false;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0, n = 0, r = 0;
    for (int i = 0; i < p->n; i++) {
        const cuadro_t *c = &p->c[i];
        if (!c->sel) continue;
        n++; r = c->rot;
        if (!hay) { x0 = c->x; y0 = c->y; x1 = c->x + c->l; y1 = c->y + c->a; hay = true; continue; }
        if (c->x < x0) x0 = c->x;
        if (c->y < y0) y0 = c->y;
        if (c->x + c->l > x1) x1 = c->x + c->l;
        if (c->y + c->a > y1) y1 = c->y + c->a;
    }
    *x = px + x0; *y = py + y0; *l = x1 - x0; *a = y1 - y0; *rot = n == 1 ? r : 0;
    return hay;
}
static void sync_sel(void)
{
    int x, y, l, a, r;
    if (sel_caja(&x, &y, &l, &a, &r)) edvista_selecionar(&vs, x, y, l, a, r);
    else edvista_selecionar(&vs, 0, 0, 0, 0, 0);
}
static void sel_cambio(void) { sync_sel(); cargar_inspetor(); registrar("quati: seleccion %d cuadros pagina %d\n", n_sel(), cur + 1); }

/* Selecciona lo que tenga el mismo grupo que c. */
static void sel_grupo(pagina_t *p, cuadro_t *c)
{
    c->sel = true;
    if (c->grupo) for (int i = 0; i < p->n; i++) if (p->c[i].grupo == c->grupo) p->c[i].sel = true;
}

/* ------------------------------------------------------------ historial */
typedef struct { snap_t *antes, *despues; } cmd_t;
static void abas_ajustar(void) { if (cur >= n_vista()) cur = n_vista() - 1; if (cur < 0) cur = 0; }
static void tras_restaurar(void)
{
    ed_id = 0;
    abas_ajustar();
    lay_invalidar(); wa_vaciar();
    sync_sel();
    cargar_inspetor();
    sucio = true;
}
static void cmd_aplicar(void *d, bool refazer)
{
    cmd_t *c = d;
    snap_t *s = refazer ? c->despues : c->antes;
    snap_aplicar(s);
    snap_soltar(ult);
    ult = snap_ref(s);
    tras_restaurar();
}
static void cmd_liberar(void *d) { cmd_t *c = d; snap_soltar(c->antes); snap_soltar(c->despues); libera(c); }
static void historial_reiniciar(void) { ed_desfazer_limpar(&pilha); snap_soltar(ult); ult = snap_tomar(); }
static void commit(const char *nombre)
{
    lay_invalidar();
    snap_t *n = snap_tomar();
    cmd_t *c = aloca(sizeof *c);
    if (!n || !c) { snap_soltar(n); libera(c); dizer(_("Sin memoria para deshacer")); return; }
    c->antes = ult; c->despues = n;
    ult = snap_ref(n);
    if (!ed_desfazer_registrar(&pilha, nombre, cmd_aplicar, cmd_liberar, c)) cmd_liberar(c);
    sucio = true;
    registrar("quati: orden %s (%d paginas)\n", nombre, D.npag);
}

/* ------------------------------------------------------------ edición de texto */
static historia_t *his_ed(void)
{
    cuadro_t *c = ed_id ? cuadro_por_id(ed_id, NULL) : NULL;
    return c && c->tipo == Q_TEXTO && c->his >= 0 && c->his < D.nhis ? &D.his[c->his] : NULL;
}
static disp_t *lay_ed(void)
{
    cuadro_t *c = ed_id ? cuadro_por_id(ed_id, NULL) : NULL;
    if (!c) return NULL;
    lay_todo();
    return &LAY[c->his];
}
static void ed_rango(int *a, int *b) { *a = ed_cur < ed_anc ? ed_cur : ed_anc; *b = ed_cur < ed_anc ? ed_anc : ed_cur; }
static int ed_estilo_en(historia_t *h, int off)       /* el estilo del carácter anterior (o del primero) */
{
    if (h->n == 0) { estilo_t e = est_defecto(); return est_buscar(&e); }
    if (off > 0) return h->s[off - 1];
    return h->s[0];
}
static void formato_actualizar(void);
static par_t par_actual(void);
static void aplicar_nivel(int d);
static void tabla_celdas_q(int que);
static bool tabla_desborda(const cuadro_t *c);
static void ed_empezar(int id)
{
    cuadro_t *c = cuadro_por_id(id, NULL);
    if (!c || c->tipo != Q_TEXTO || c->his < 0) return;
    ed_id = id; ed_pend = -1; ed_x_pref = -1;
    ed_cur = ed_anc = D.his[c->his].n;
    registrar("quati: editar texto cuadro %d\n", id);
    formato_actualizar();
}
static void ed_terminar(bool guardar)
{
    if (!ed_id) return;
    { historia_t *h = his_ed(); if (h) registrar("quati: texto cuadro %d: %d caracteres\n", ed_id, h->n); }
    ed_id = 0; ed_pend = -1;
    if (guardar) commit(_("Editar texto"));
    sync_sel(); cargar_inspetor();
}
static void ed_borrar_sel(void)
{
    historia_t *h = his_ed();
    int a, b;
    ed_rango(&a, &b);
    if (h && b > a) { his_reemplazar(h, a, b, "", 0, 0); ed_cur = ed_anc = a; lay_invalidar(); }
}
static void ed_insertar(const char *t, int n)
{
    historia_t *h = his_ed();
    if (!h) return;
    ed_borrar_sel();
    int st = ed_pend >= 0 ? ed_pend : ed_estilo_en(h, ed_cur);
    if (his_reemplazar(h, ed_cur, ed_cur, t, n, st)) { ed_cur += n; ed_anc = ed_cur; }
    lay_invalidar(); sucio = true;
}
static void ed_pos_vertical(int dir, bool mayus)
{
    disp_t *d = lay_ed();
    historia_t *h = his_ed();
    if (!d || !h) return;
    lay_todo();
    d = lay_ed();
    int fid, x, y, alto;
    if (!lay_cursor(d, ed_cur, &fid, &x, &y, &alto)) return;
    if (ed_x_pref < 0) ed_x_pref = x;
    int destino = lay_pos_en(d, fid, ed_x_pref, y + alto / 2 + dir * alto);
    if (destino < 0) return;
    ed_cur = destino;
    if (!mayus) ed_anc = ed_cur;
}
static void ed_copiar(bool cortar)
{
    historia_t *h = his_ed();
    int a, b;
    ed_rango(&a, &b);
    if (!h || b <= a) return;
    copiar_texto(h->t + a, (unsigned)(b - a));
    if (cortar) { ed_borrar_sel(); }
}
static void ed_pegar(void)
{
    char buf[4096];
    int n = colar_texto(buf, sizeof buf);
    if (n <= 0) return;
    for (int i = 0; i < n && buf[i]; i++) if (buf[i] == '\r') buf[i] = ' ';
    ed_insertar(buf, (int)tam_texto(buf));
}
/* Tecla de edición. Devuelve true si la tomó. */
static bool ed_tecla(const evento_t *e)
{
    historia_t *h = his_ed();
    if (!h) { ed_id = 0; return false; }
    unsigned t = e->tecla;
    bool ctrl = (e->modificadores & 2) != 0, mayus = (e->modificadores & 1) != 0;
    if (ctrl) {
        switch (t) {
        case 1: ed_anc = 0; ed_cur = h->n; return true;
        case 3: ed_copiar(false); return true;
        case 24: ed_copiar(true); return true;
        case 22: ed_pegar(); return true;
        case 2: return false;          /* negrita, cursiva y subrayado los trata la acción */
        case 9: case 21: case 26: case 25: return false;
        default: break;
        }
    }
    if (t == TECLA_ESC) { ed_terminar(true); return true; }
    if (t == TECLA_ESQUERDA) { if (ed_cur > 0) ed_cur--; if (!mayus) ed_anc = ed_cur; ed_x_pref = -1; return true; }
    if (t == TECLA_DIREITA) { if (ed_cur < h->n) ed_cur++; if (!mayus) ed_anc = ed_cur; ed_x_pref = -1; return true; }
    if (t == TECLA_CIMA) { ed_pos_vertical(-1, mayus); return true; }
    if (t == TECLA_BAIXO) { ed_pos_vertical(1, mayus); return true; }
    if (t == TECLA_HOME || t == TECLA_END) {
        disp_t *d = lay_ed();
        const linea_t *l = d ? lay_linea_de(d, ed_cur) : NULL;
        if (l) ed_cur = t == TECLA_HOME ? l->ini : l->fin;
        if (!mayus) ed_anc = ed_cur;
        ed_x_pref = -1;
        return true;
    }
    if (t == 8) {                                           /* retroceso */
        if (ed_cur == ed_anc && ed_cur > 0) ed_anc = ed_cur - 1;
        ed_borrar_sel(); sucio = true; ed_x_pref = -1;
        return true;
    }
    if (t == TECLA_DELETE) {
        if (ed_cur == ed_anc && ed_cur < h->n) ed_anc = ed_cur + 1;
        ed_borrar_sel(); sucio = true; ed_x_pref = -1;
        return true;
    }
    if (t == 13 || t == '\n') { ed_insertar("\n", 1); ed_x_pref = -1; return true; }
    if (t == 9) {                       /* Tab y Mayús+Tab: nivel de la lista, o un tabulador */
        par_t pa = par_actual();
        if (pa.lista) { aplicar_nivel(mayus ? -1 : 1); return true; }
        if (mayus) return true;
        ed_insertar("\t", 1); ed_x_pref = -1;
        return true;
    }
    if (t >= 32 && t < 256 && !ctrl && !(e->modificadores & 4)) { char c = (char)t; ed_insertar(&c, 1); ed_x_pref = -1; return true; }
    return false;
}

/* ------------------------------------------------------------ formato del texto */
/* A qué historias y rango se aplica un cambio de formato. */
static void aplicar_fmt(const fmt_t *f)
{
    if (ed_id) {
        historia_t *h = his_ed();
        int a, b;
        ed_rango(&a, &b);
        if (!h) return;
        if (b > a) his_formato(h, a, b, f);
        else {                                              /* sin selección: vale para lo que se escriba a partir de ahora */
            estilo_t e = est_aplicar(&D.est[ed_pend >= 0 ? ed_pend : ed_estilo_en(h, ed_cur)], f);
            ed_pend = est_buscar(&e);
        }
        lay_invalidar();
        commit(_("Formato del texto"));
        return;
    }
    int hecho[MAXHIS], nh = 0;
    pagina_t *p = P();
    for (int i = 0; i < p->n; i++) {
        cuadro_t *c = &p->c[i];
        if (!c->sel || c->tipo != Q_TEXTO || c->his < 0) continue;
        bool ya = false;
        for (int k = 0; k < nh; k++) if (hecho[k] == c->his) ya = true;
        if (ya) continue;
        hecho[nh++] = c->his;
        his_formato(&D.his[c->his], 0, D.his[c->his].n, f);
    }
    if (nh) { lay_invalidar(); commit(_("Formato del texto")); }
}
static estilo_t estilo_actual(bool *hay)
{
    estilo_t e = est_defecto();
    *hay = false;
    if (ed_id) {
        historia_t *h = his_ed();
        if (h) { e = D.est[ed_pend >= 0 ? ed_pend : ed_estilo_en(h, ed_cur)]; *hay = true; }
        return e;
    }
    cuadro_t *c = sel_primero();
    if (c && c->tipo == Q_TEXTO && c->his >= 0 && D.his[c->his].n > 0) { e = D.est[D.his[c->his].s[0]]; *hay = true; }
    return e;
}
/* ---- formato por párrafo (D537): se aplica a los párrafos de la selección del texto en edición; sin edición, a todos los de los cuadros elegidos */
typedef void (*par_fn_t)(par_t *p, int arg, const void *dat);
static int par_aplicar(par_fn_t fn, int arg, const void *dat)
{
    int hecho = 0;
    if (ed_id) {
        historia_t *h = his_ed();
        if (!h) return 0;
        int a, b;
        ed_rango(&a, &b);
        int p0 = his_par_de(h, a), p1 = his_par_de(h, b);
        for (int k = p0; k <= p1; k++) { par_t *p = par_mod(h, k); if (p) { fn(p, arg, dat); hecho++; } }
        return hecho;
    }
    int visto[MAXHIS], nv = 0;
    pagina_t *pg = P();
    for (int i = 0; i < pg->n; i++) {
        const cuadro_t *c = &pg->c[i];
        if (!c->sel || c->tipo != Q_TEXTO || c->his < 0 || c->his >= D.nhis) continue;
        bool ya = false;
        for (int q = 0; q < nv; q++) if (visto[q] == c->his) ya = true;
        if (ya) continue;
        visto[nv++] = c->his;
        historia_t *h = &D.his[c->his];
        int np = his_npar(h);
        for (int k = 0; k < np; k++) { par_t *p = par_mod(h, k); if (p) { fn(p, arg, dat); hecho++; } }
    }
    return hecho;
}
/* El párrafo con el que se muestra el formato: el del cursor, o el primero del texto del cuadro elegido. */
static par_t par_actual(void)
{
    historia_t *h = NULL;
    int k = 0;
    if (ed_id) { h = his_ed(); if (h) k = his_par_de(h, ed_cur); }
    else { cuadro_t *c = sel_primero(); if (c && c->tipo == Q_TEXTO && c->his >= 0 && c->his < D.nhis) h = &D.his[c->his]; }
    if (!h) { par_t v; memset(&v, 0, sizeof v); return v; }
    return *par_ver(h, k);
}
static int alin_actual(void)
{
    cuadro_t *c = ed_id ? cuadro_por_id(ed_id, NULL) : sel_primero();
    if (!c || c->tipo != Q_TEXTO || c->his < 0) return -1;
    par_t p = par_actual();
    return p.alin1 ? p.alin1 - 1 : D.his[c->his].alin;
}
static void formato_actualizar(void)
{
    bool hay;
    estilo_t e = estilo_actual(&hay);
    fb[FB_NEG].ativo = (e.est & 1) != 0; fb[FB_CUR].ativo = (e.est & 2) != 0; fb[FB_SUB].ativo = e.sub != 0;
    int al = alin_actual();
    for (int k = 0; k < 4; k++) fb[FB_IZQ + k].ativo = al == k;
    par_t pa = par_actual();
    fb[FB_VINETA].ativo = pa.lista >= LI_DISCO && pa.lista < LI_NUM; fb[FB_NUMERO].ativo = pa.lista >= LI_NUM;
    combo_fuentes_definir(&cfam, fam_resolver(e.fam));
    copia_texto(cfam.texto, e.fam, sizeof cfam.texto);
    char t[16];
    formatar_texto(t, sizeof t, "%d", e.tam);
    combo_definir(&cb_tam, t);
    cuadro_t *c = ed_id ? cuadro_por_id(ed_id, NULL) : sel_primero();
    int it = c && c->tipo == Q_TEXTO && c->his >= 0 ? (pa.inter ? pa.inter : D.his[c->his].inter) : 100;
    formatar_texto(t, sizeof t, "%d%%", it);
    combo_definir(&cb_inter, t);
    combo_definir(&cb_estilo, pa.estilo > 0 && pa.estilo <= D.npest ? D.pest[pa.estilo - 1].nombre : "");
}
static void f_alin(par_t *p, int a, const void *d) { (void)d; p->alin1 = (uint8_t)(a + 1); }
static void f_inter(par_t *p, int a, const void *d) { (void)d; p->inter = a; }
static void f_lista(par_t *p, int a, const void *d) { (void)d; p->lista = (uint8_t)a; if (!a) p->nivel = 0; }
static void f_nivel(par_t *p, int a, const void *d) { (void)d; if (p->lista) p->nivel = (uint8_t)limitar_i((int)p->nivel + a, 0, 3); }
static void f_copiar(par_t *p, int a, const void *d)
{
    const par_t *o = d;
    (void)a;
    int estilo = p->estilo;
    *p = *o;
    p->estilo = estilo;
}
static void aplicar_alin(int al)
{
    if (par_aplicar(f_alin, al, NULL)) { lay_invalidar(); commit(_("Alineación")); formato_actualizar(); }
}
static void aplicar_inter(int pct)
{
    if (par_aplicar(f_inter, pct, NULL)) { lay_invalidar(); commit(_("Interlineado")); }
}
static void aplicar_lista(int tipo)
{
    par_t pa = par_actual();
    if (tipo && pa.lista == tipo) tipo = 0;                                   /* pulsar otra vez la quita */
    if (par_aplicar(f_lista, tipo, NULL)) { lay_invalidar(); commit(tipo ? _("Viñetas y numeración") : _("Quitar viñetas")); formato_actualizar(); }
}
static void aplicar_nivel(int d)
{
    if (par_aplicar(f_nivel, d, NULL)) { lay_invalidar(); commit(_("Nivel de la lista")); }
}
/* Diálogo de párrafo (el mismo de Pluma): alineación, sangrías, interlineado y espacios. */
static void dialogo_parrafo_quati(void)
{
    par_t pa = par_actual();
    rte_par_t r;
    memset(&r, 0, sizeof r);
    r.alin = (uint8_t)(alin_actual() < 0 ? 0 : alin_actual());
    r.marcador = pa.lista ? 1 : 0;
    r.esq = (int16_t)dmm_tw(pa.sangi); r.dir = (int16_t)dmm_tw(pa.sangd); r.prim = (int16_t)dmm_tw(pa.sang1);
    r.interlin = (uint16_t)(pa.inter ? pa.inter : 100);
    r.antes = (int16_t)dmm_tw(pa.antes); r.depois = (int16_t)dmm_tw(pa.desp);
    if (!dialogo_paragrafo(&r)) return;
    pa.alin1 = (uint8_t)(r.alin + 1);
    pa.lista = r.marcador ? (pa.lista ? pa.lista : LI_DISCO) : 0;
    pa.sangi = tw_dmm(r.esq); pa.sangd = tw_dmm(r.dir); pa.sang1 = tw_dmm(r.prim);
    pa.inter = r.interlin; pa.antes = tw_dmm(r.antes); pa.desp = tw_dmm(r.depois);
    if (par_aplicar(f_copiar, 0, &pa)) { lay_invalidar(); commit(_("Párrafo")); formato_actualizar(); }
}
/* Tabuladores en texto: «50c 120d. 170p» = posición en mm, tipo (i izquierda, c centro, d derecha, p decimal) y relleno (. - _). */
static void tabs_a_texto(const par_t *p, char *o, int max)
{
    o[0] = 0;
    for (int i = 0; i < p->ntab; i++) {
        char z[24];
        int d = p->tab[i].pos;
        formatar_texto(z, sizeof z, "%s%d%s%c%s", i ? " " : "", d / 10, d % 10 ? ",5" : "", "icdp"[p->tab[i].tipo], p->tab[i].rell == REL_PUNTOS ? "." : p->tab[i].rell == REL_GUIONES ? "-" : p->tab[i].rell == REL_LINEA ? "_" : "");
        junta_texto(o, z, (size_t)max);
    }
}
static void tabs_de_texto(par_t *p, const char *t)
{
    p->ntab = 0;
    while (*t && p->ntab < MAXTAB) {
        while (*t == ' ' || *t == ';') t++;
        if (!*t) break;
        int mm = 0, dec = 0;
        bool hay = false;
        while (*t >= '0' && *t <= '9') { mm = mm * 10 + (*t++ - '0'); hay = true; }
        if (*t == ',' || *t == '.') { t++; if (*t >= '0' && *t <= '9') { dec = *t - '0'; t++; hay = true; } while (*t >= '0' && *t <= '9') t++; }
        int tipo = TAB_IZQ, rell = REL_NADA;
        if (*t == 'c' || *t == 'C') { tipo = TAB_CEN; t++; }
        else if (*t == 'd' || *t == 'D') { tipo = TAB_DER; t++; }
        else if (*t == 'p' || *t == 'P') { tipo = TAB_DEC; t++; }
        else if (*t == 'i' || *t == 'I') t++;
        if (*t == '.') { rell = REL_PUNTOS; t++; } else if (*t == '-') { rell = REL_GUIONES; t++; } else if (*t == '_') { rell = REL_LINEA; t++; }
        if (hay) { p->tab[p->ntab].pos = limitar_i(mm * 10 + dec, 0, 6000); p->tab[p->ntab].tipo = (uint8_t)tipo; p->tab[p->ntab].rell = (uint8_t)rell; p->ntab++; }
        else if (*t) t++;
    }
    par_tabs_ordenar(p);
}
static void f_campo(par_t *p, int campo, const void *d)
{
    int v = *(const int *)d;
    switch (campo) {
    case 0: p->sangi = v; break;
    case 1: p->sang1 = v; break;
    case 2: p->sangd = v; break;
    case 3: p->antes = v; break;
    case 4: p->desp = v; break;
    case 5: p->lista = (uint8_t)limitar_i(v, 0, LI_N - 1); if (!v) p->nivel = 0; break;
    case 6: p->nivel = (uint8_t)limitar_i(v, 0, 3); break;
    default: break;
    }
}
static void f_tabs(par_t *p, int a, const void *d) { (void)a; tabs_de_texto(p, d); }
static void dialogo_tabuladores(void)
{
    par_t pa = par_actual();
    char t[120];
    tabs_a_texto(&pa, t, sizeof t);
    if (!pedir_texto(_("Tabuladores"), _("Posición en mm y tipo: i izquierda, c centro, d derecha, p decimal; punto, guion o subrayado tras la letra rellena. Ejemplo: 50c 120d."), t, sizeof t)) return;
    if (par_aplicar(f_tabs, 0, t)) { lay_invalidar(); commit(_("Tabuladores")); }
}

/* ---- estilos con nombre (D537) */
static void f_estilo(par_t *p, int a, const void *d) { (void)p; (void)a; (void)d; }
static void aplicar_pestilo(int idx)
{
    if (idx < 0 || idx >= D.npest) return;
    int hecho = 0;
    if (ed_id) {
        historia_t *h = his_ed();
        if (!h) return;
        int a, b;
        ed_rango(&a, &b);
        for (int k = his_par_de(h, a); k <= his_par_de(h, b); k++) { pest_aplicar(h, k, idx); hecho++; }
        ed_pend = -1;
    } else {
        pagina_t *pg = P();
        for (int i = 0; i < pg->n; i++) {
            const cuadro_t *c = &pg->c[i];
            if (!c->sel || c->tipo != Q_TEXTO || c->his < 0 || c->his >= D.nhis) continue;
            for (int k = 0; k < his_npar(&D.his[c->his]); k++) { pest_aplicar(&D.his[c->his], k, idx); hecho++; }
        }
    }
    (void)f_estilo;
    if (hecho) { lay_invalidar(); commit(_("Aplicar estilo")); formato_actualizar(); }
}
static void aplicar_cestilo(int idx)
{
    if (idx < 0 || idx >= D.ncest) return;
    if (ed_id) {
        historia_t *h = his_ed();
        int a, b;
        ed_rango(&a, &b);
        if (!h) return;
        if (b > a) cest_aplicar(h, a, b, idx);
        else { estilo_t e = D.cest[idx].e; e.cest = idx + 1; ed_pend = est_buscar(&e); }
    } else {
        pagina_t *pg = P();
        for (int i = 0; i < pg->n; i++) { const cuadro_t *c = &pg->c[i]; if (c->sel && c->tipo == Q_TEXTO && c->his >= 0 && c->his < D.nhis) cest_aplicar(&D.his[c->his], 0, D.his[c->his].n, idx); }
    }
    lay_invalidar(); commit(_("Aplicar estilo de carácter")); formato_actualizar();
}
static int nombre_pedir(const char *titulo, const char *preg, char *n, int max)
{
    n[0] = 0;
    if (!pedir_texto(titulo, preg, n, max) || !n[0]) return 0;
    return 1;
}
static void pestilo_nuevo(void)
{
    char n[32];
    if (!nombre_pedir(_("Estilo de párrafo"), _("Nombre del estilo nuevo (si existe, se redefine):"), n, sizeof n)) return;
    historia_t *h = NULL;
    int k = 0;
    if (ed_id) { h = his_ed(); if (h) k = his_par_de(h, ed_cur); }
    else { cuadro_t *c = sel_primero(); if (c && c->tipo == Q_TEXTO && c->his >= 0 && c->his < D.nhis) h = &D.his[c->his]; }
    if (!h) { dizer(_("Elige un texto")); return; }
    par_t pa = *par_ver(h, k);
    int a, b;
    par_limites(h, k, &a, &b);
    estilo_t e = D.est[h->n ? h->s[a < h->n ? a : h->n - 1] : 0];
    int idx = pest_definir(n, &pa, &e);
    if (idx < 0) { dizer(_("Demasiados estilos")); return; }
    par_mod(h, k)->estilo = idx + 1;
    pest_propagar(idx);
    commit(_("Crear estilo de párrafo"));
    dizer(_("Estilo creado")); cargar_inspetor();
}
static void pestilo_actualizar(void)
{
    historia_t *h = NULL;
    int k = 0;
    if (ed_id) { h = his_ed(); if (h) k = his_par_de(h, ed_cur); }
    else { cuadro_t *c = sel_primero(); if (c && c->tipo == Q_TEXTO && c->his >= 0 && c->his < D.nhis) h = &D.his[c->his]; }
    if (!h) { dizer(_("Elige un texto")); return; }
    par_t pa = *par_ver(h, k);
    if (pa.estilo <= 0 || pa.estilo > D.npest) { dizer(_("Este párrafo no tiene estilo con nombre")); return; }
    int a, b;
    par_limites(h, k, &a, &b);
    estilo_t e = D.est[h->n ? h->s[a < h->n ? a : h->n - 1] : 0];
    int idx = pa.estilo - 1;
    pest_definir(D.pest[idx].nombre, &pa, &e);
    int n = pest_propagar(idx);
    commit(_("Actualizar estilo de párrafo"));
    char t[80];
    formatar_texto(t, sizeof t, "%s: %d", _("Párrafos actualizados"), n);
    dizer(t);
}
static void pestilo_borrar(void)
{
    char n[32];
    if (!nombre_pedir(_("Eliminar estilo de párrafo"), _("Nombre del estilo a eliminar (los párrafos conservan su aspecto):"), n, sizeof n)) return;
    int i = pest_buscar(n);
    if (i < 0) { dizer(_("No existe ese estilo")); return; }
    pest_borrar(i);
    commit(_("Eliminar estilo de párrafo")); cargar_inspetor();
}
static void cestilo_nuevo(bool actualizar)
{
    char n[32];
    if (!nombre_pedir(actualizar ? _("Actualizar estilo de carácter") : _("Estilo de carácter"), _("Nombre del estilo:"), n, sizeof n)) return;
    bool hay;
    estilo_t e = estilo_actual(&hay);
    if (actualizar && cest_buscar(n) < 0) { dizer(_("No existe ese estilo")); return; }
    int idx = cest_definir(n, &e);
    if (idx < 0) { dizer(_("Demasiados estilos")); return; }
    if (actualizar) cest_propagar(idx);
    else if (ed_id) { historia_t *h = his_ed(); int a, b; ed_rango(&a, &b); if (h && b > a) cest_aplicar(h, a, b, idx); }
    commit(actualizar ? _("Actualizar estilo de carácter") : _("Crear estilo de carácter")); cargar_inspetor();
}
static void cestilo_borrar(void)
{
    char n[32];
    if (!nombre_pedir(_("Eliminar estilo de carácter"), _("Nombre del estilo a eliminar:"), n, sizeof n)) return;
    int i = cest_buscar(n);
    if (i < 0) { dizer(_("No existe ese estilo")); return; }
    cest_borrar(i);
    commit(_("Eliminar estilo de carácter")); cargar_inspetor();
}

/* ------------------------------------------------------------ acciones sobre el modelo */
static void titulo(void)
{
    char t[300];
    const char *n = ruta_arch[0] ? acha_ultimo_char(ruta_arch, '/') : NULL;
    formatar_texto(t, sizeof t, "%s%s - Quati", n ? n + 1 : ruta_arch[0] ? ruta_arch : _("Sin título"), sucio ? "*" : "");
    if (jn) titulo_janela(jn->id, t);
}

static cuadro_t *nuevo_cuadro_en(int tipo, int lx, int ly, int l, int a)
{
    pagina_t *p = P();
    cuadro_t *c = pag_nuevo_cuadro(p);
    if (!c) { dizer(_("La página está llena")); return NULL; }
    c->tipo = tipo; c->x = lx; c->y = ly; c->l = l; c->a = a;
    switch (tipo) {
    case Q_TEXTO: c->his = his_nueva(""); if (c->his < 0) { p->n--; dizer(_("Demasiados textos")); return NULL; } break;
    case Q_FORMA: c->sub = forma_sel; c->relleno = col_relleno_def; c->linea = col_linea_def; c->grosor = 8; break;
    case Q_LINEA: c->linea = 0xFF222222; c->grosor = 10; break;
    case Q_WORDART: copia_texto(c->wtxt, "WordArt", sizeof c->wtxt); c->west = 3; wordart_padrao(c->west, &c->wfam, &c->wsty); break;
    case Q_TABLA: copia_texto(c->celdas, _("Columna 1\tColumna 2\tColumna 3\n\t\t\n\t\t"), sizeof c->celdas); c->linea = 0xFF666666; break;
    case Q_GAL: c->relleno = col_relleno_def; c->linea = col_linea_def; c->grosor = 8; break;
    }
    sel_limpiar();
    c->sel = true;
    return c;
}
static int iman_local(int v) { return edvista_iman(&vs, v); }

/* Crea el cuadro de la herramienta armada con el rectángulo arrastrado (en mundo). */
static void crear_con_herramienta(int wx0, int wy0, int wx1, int wy1)
{
    int k = pag_en((wx0 + wx1) / 2, (wy0 + wy1) / 2);
    if (k < 0) k = pag_en(wx0, wy0);
    if (k < 0) { dizer(_("Dibuja dentro de una página")); return; }
    cur = k;
    int px, py;
    pag_pos(k, &px, &py);
    int x = iman_local(wx0 < wx1 ? wx0 : wx1) - px, y = iman_local(wy0 < wy1 ? wy0 : wy1) - py;
    int l = wx0 < wx1 ? wx1 - wx0 : wx0 - wx1, a = wy0 < wy1 ? wy1 - wy0 : wy0 - wy1;
    int tipo = herr == H_TEXTO ? Q_TEXTO : herr == H_FORMA ? Q_FORMA : herr == H_LINEA ? Q_LINEA : herr == H_WORDART ? Q_WORDART : Q_TABLA;
    bool defecto = l < 60 && a < 60;
    if (defecto) { l = tipo == Q_LINEA ? 400 : tipo == Q_TEXTO ? 600 : 500; a = tipo == Q_LINEA ? 0 : tipo == Q_TEXTO ? 200 : tipo == Q_WORDART ? 150 : 300; }
    if (tipo == Q_LINEA && a < 4 && wy0 != wy1) a = 0;
    cuadro_t *c = nuevo_cuadro_en(tipo, x, y, l, a);
    herr = H_SEL;
    if (!c) return;
    if (tipo == Q_LINEA && wy1 < wy0 && wx1 > wx0) c->sub = 1;
    if (tipo == Q_LINEA && wx1 < wx0 && wy1 > wy0) c->sub = 1;
    if (tipo == Q_WORDART) {
        char t[TXT_WA];
        copia_texto(t, "WordArt", sizeof t);
        if (pedir_texto("WordArt", _("Texto:"), t, sizeof t) && t[0]) copia_texto(c->wtxt, t, sizeof c->wtxt);
        if (defecto) { c->l = 1000; c->a = 300; }
        wordart_ajustar(c);
    }
    registrar("quati: nuevo cuadro %d tipo %s en pagina %d: %d %d %d %d\n", c->id, TIPO_CLAVE[tipo], k + 1, c->x, c->y, c->l, c->a);
    sel_cambio();
    commit(_("Insertar cuadro"));
    if (tipo == Q_TEXTO) ed_empezar(c->id);
}

static void borrar_sel(void)
{
    pagina_t *p = P();
    if (!n_sel()) return;
    for (int i = p->n - 1; i >= 0; i--) if (p->c[i].sel) cuadro_borrar_en(p, i);
    sel_cambio();
    commit(_("Borrar"));
}
static void clip_liberar(void) { for (int i = 0; i < MAXC; i++) { libera(clip_his[i].t); libera(clip_his[i].s); libera(clip_his[i].par); memset(&clip_his[i], 0, sizeof clip_his[i]); } clip_n = 0; }
static void copiar_sel(void)
{
    pagina_t *p = P();
    clip_liberar();
    memcpy(clip_est, D.est, sizeof clip_est); clip_nest = D.nest;
    for (int i = 0; i < p->n && clip_n < MAXC; i++) {
        if (!p->c[i].sel) continue;
        const cuadro_t *c = &p->c[i];
        clip[clip_n] = *c;
        if (c->tipo == Q_TEXTO && c->his >= 0 && c->his < D.nhis) {
            const historia_t *h = &D.his[c->his];
            clip_his[clip_n].t = aloca((size_t)h->n + 1); clip_his[clip_n].s = aloca((size_t)h->n + 1);
            if (clip_his[clip_n].t && clip_his[clip_n].s) {
                memcpy(clip_his[clip_n].t, h->t, (size_t)h->n + 1); memcpy(clip_his[clip_n].s, h->s, (size_t)h->n);
                clip_his[clip_n].n = h->n; clip_his[clip_n].alin = h->alin; clip_his[clip_n].inter = h->inter;
                if (h->npar > 0) { clip_his[clip_n].par = aloca(sizeof(par_t) * (size_t)h->npar); if (clip_his[clip_n].par) { memcpy(clip_his[clip_n].par, h->par, sizeof(par_t) * (size_t)h->npar); clip_his[clip_n].npar = h->npar; } }
            }
        }
        clip_n++;
    }
    clip_veces = 0;
    registrar("quati: copiado %d cuadros\n", clip_n);
}
/* Un cuadro de texto pegado necesita su propia historia: se hace con el texto guardado al copiar. */
static bool historia_de_clip(cuadro_t *c, int k)
{
    if (c->tipo != Q_TEXTO) return true;
    int h = his_nueva("");
    if (h < 0) return false;
    historia_t *n = &D.his[h];
    const int cn = clip_his[k].n;
    if (clip_his[k].t && his_asegurar(n, cn)) {
        memcpy(n->t, clip_his[k].t, (size_t)cn + 1);
        for (int i = 0; i < cn; i++) { estilo_t e = clip_est[clip_his[k].s[i] < clip_nest ? clip_his[k].s[i] : 0]; n->s[i] = (uint8_t)est_buscar(&e); }
        n->n = cn;
    }
    n->alin = clip_his[k].alin; n->inter = clip_his[k].inter ? clip_his[k].inter : 100;
    for (int i = 0; i < clip_his[k].npar; i++) { par_t *pp = par_mod(n, i); if (pp) *pp = clip_his[k].par[i]; }
    c->his = h; c->sig = 0;
    return true;
}
/* Una historia del documento clonada para una página duplicada. */
static bool clonar_historia(cuadro_t *c)
{
    if (c->tipo != Q_TEXTO || c->his < 0 || c->his >= D.nhis) return true;
    int origen = c->his;
    int h = his_nueva("");
    if (h < 0) return false;
    if (origen >= D.nhis) return false;
    historia_t *o = &D.his[origen], *n = &D.his[h];
    if (!his_asegurar(n, o->n)) return false;
    memcpy(n->t, o->t, (size_t)o->n + 1); memcpy(n->s, o->s, (size_t)o->n);
    n->n = o->n; n->alin = o->alin; n->inter = o->inter;
    for (int i = 0; i < o->npar; i++) { par_t *pp = par_mod(n, i); if (pp) *pp = o->par[i]; }
    c->his = h; c->sig = 0;
    return true;
}
static void pegar_clip(void)
{
    pagina_t *p = P();
    if (!clip_n) return;
    clip_veces++;
    sel_limpiar();
    for (int i = 0; i < clip_n; i++) {
        cuadro_t *c = pag_nuevo_cuadro(p);
        if (!c) { dizer(_("La página está llena")); break; }
        int id = c->id;
        *c = clip[i];
        c->id = id; c->sel = true; c->grupo = 0; c->sig = 0;
        c->x += 40 * clip_veces; c->y += 40 * clip_veces;
        if (!historia_de_clip(c, i)) { p->n--; break; }
    }
    sel_cambio();
    commit(_("Pegar"));
}
static void duplicar_sel(void) { copiar_sel(); pegar_clip(); }
static void seleccionar_todo(void) { pagina_t *p = P(); for (int i = 0; i < p->n; i++) p->c[i].sel = true; sel_cambio(); }

static void orden_z(bool frente)
{
    pagina_t *p = P();
    if (!n_sel()) return;
    cuadro_t *tmp = aloca(sizeof(cuadro_t) * (size_t)p->n);
    if (!tmp) return;
    int m = 0;
    if (!frente) for (int i = 0; i < p->n; i++) if (p->c[i].sel) tmp[m++] = p->c[i];
    for (int i = 0; i < p->n; i++) if (!p->c[i].sel) tmp[m++] = p->c[i];
    if (frente) for (int i = 0; i < p->n; i++) if (p->c[i].sel) tmp[m++] = p->c[i];
    memcpy(p->c, tmp, sizeof(cuadro_t) * (size_t)p->n);
    libera(tmp);
    commit(frente ? _("Traer al frente") : _("Enviar atrás"));
}
static void agrupar(bool si)
{
    pagina_t *p = P();
    if (si && n_sel() < 2) { dizer(_("Elige al menos dos cuadros")); return; }
    int g = D.sig_id++;
    for (int i = 0; i < p->n; i++) if (p->c[i].sel) p->c[i].grupo = si ? g : 0;
    commit(si ? _("Agrupar") : _("Desagrupar"));
}
static void alinear(int modo)
{
    pagina_t *p = P();
    int x, y, l, a, r;
    if (!sel_caja(&x, &y, &l, &a, &r)) return;
    int px, py;
    pag_pos(cur, &px, &py);
    x -= px; y -= py;
    bool uno = n_sel() == 1;
    if (uno) { x = 0; y = 0; l = D.ancho; a = D.alto; }          /* un solo cuadro: respecto a la página */
    for (int i = 0; i < p->n; i++) {
        cuadro_t *f = &p->c[i];
        if (!f->sel) continue;
        switch (modo) {
        case A_AL_IZQ: f->x = x; break;
        case A_AL_CEN: f->x = x + (l - f->l) / 2; break;
        case A_AL_DER: f->x = x + l - f->l; break;
        case A_AL_ARR: f->y = y; break;
        case A_AL_MED: f->y = y + (a - f->a) / 2; break;
        default: f->y = y + a - f->a; break;
        }
    }
    sync_sel(); cargar_inspetor();
    commit(_("Alinear"));
}
static void distribuir(bool horiz)
{
    pagina_t *p = P();
    int idx[MAXC], n = 0;
    for (int i = 0; i < p->n; i++) if (p->c[i].sel) idx[n++] = i;
    if (n < 3) { dizer(_("Elige al menos tres cuadros")); return; }
    for (int a = 1; a < n; a++) {
        int v = idx[a], b = a - 1;
        while (b >= 0 && (horiz ? p->c[idx[b]].x > p->c[v].x : p->c[idx[b]].y > p->c[v].y)) { idx[b + 1] = idx[b]; b--; }
        idx[b + 1] = v;
    }
    cuadro_t *p0 = &p->c[idx[0]], *pn = &p->c[idx[n - 1]];
    int ini = horiz ? p0->x : p0->y, fin = horiz ? pn->x + pn->l : pn->y + pn->a, suma = 0;
    for (int k = 0; k < n; k++) suma += horiz ? p->c[idx[k]].l : p->c[idx[k]].a;
    int hueco = (fin - ini - suma) / (n - 1), pos = ini;
    for (int k = 0; k < n; k++) {
        cuadro_t *f = &p->c[idx[k]];
        if (horiz) { f->x = pos; pos += f->l + hueco; } else { f->y = pos; pos += f->a + hueco; }
    }
    sync_sel(); cargar_inspetor();
    commit(_("Distribuir"));
}
static void girar90(void)
{
    pagina_t *p = P();
    int hecho = 0;
    for (int i = 0; i < p->n; i++) if (p->c[i].sel) { p->c[i].rot = (p->c[i].rot + 90) % 360; hecho++; }
    if (hecho) { sync_sel(); cargar_inspetor(); commit(_("Girar")); }
}

/* ---- enlaces entre cuadros de texto ---- */
static bool tiene_prev(const cuadro_t *c)
{
    for (int k = 0; k < D.npag; k++) for (int i = 0; i < D.pag[k].n; i++) if (D.pag[k].c[i].tipo == Q_TEXTO && D.pag[k].c[i].sig == c->id) return true;
    return false;
}
static void enlazar_con(cuadro_t *src, cuadro_t *dst)
{
    if (!src || !dst || src == dst || dst->tipo != Q_TEXTO || src->tipo != Q_TEXTO) { dizer(_("Elige otro cuadro de texto")); return; }
    if (src->sig) { dizer(_("Ese cuadro ya continúa en otro")); return; }
    if (tiene_prev(dst)) { dizer(_("El cuadro de destino ya recibe texto de otro")); return; }
    if (dst->his >= 0 && D.his[dst->his].n > 0 && dst->his != src->his) { dizer(_("El cuadro de destino debe estar vacío")); return; }
    for (cuadro_t *f = dst; f; f = f->sig ? cuadro_por_id(f->sig, NULL) : NULL) if (f == src) { dizer(_("Eso cerraría un círculo")); return; }
    src->sig = dst->id;
    for (cuadro_t *f = dst; f; f = f->sig ? cuadro_por_id(f->sig, NULL) : NULL) f->his = src->his;      /* el resto de la cadena pasa a la misma historia */
    registrar("quati: enlace %d -> %d\n", src->id, dst->id);
    commit(_("Enlazar cuadros"));
    dizer(_("Cuadros enlazados"));
}
static void romper_enlace(cuadro_t *src)
{
    if (!src || src->tipo != Q_TEXTO || !src->sig) { dizer(_("Este cuadro no continúa en otro")); return; }
    cuadro_t *dst = cuadro_por_id(src->sig, NULL);
    src->sig = 0;
    int h = his_nueva("");
    if (h >= 0) { D.his[h].alin = D.his[src->his].alin; D.his[h].inter = D.his[src->his].inter; for (cuadro_t *f = dst; f; f = f->sig ? cuadro_por_id(f->sig, NULL) : NULL) f->his = h; }
    commit(_("Romper el enlace"));
}
/* El texto sobrante continúa en un cuadro nuevo, en la página siguiente (se crea si hace falta). */
static void continuar_en_nuevo(cuadro_t *c)
{
    if (!c || c->tipo != Q_TEXTO || en_maestra) return;
    cuadro_t *ult_f = c;
    while (ult_f->sig) { cuadro_t *s = cuadro_por_id(ult_f->sig, NULL); if (!s) break; ult_f = s; }
    int donde = cur;
    cuadro_por_id(ult_f->id, &donde);
    if (donde + 1 >= D.npag) {
        if (D.npag >= MAXP || !pag_iniciar(&D.pag[D.npag], "")) { dizer(_("No caben más páginas")); return; }
        formatar_texto(D.pag[D.npag].nombre, sizeof D.pag[D.npag].nombre, "%d", D.npag + 1);
        D.pag[D.npag].maestra = D.pag[donde].maestra;
        D.npag++;
    }
    pagina_t *q = &D.pag[donde + 1];
    cuadro_t *n = pag_nuevo_cuadro(q);
    if (!n) { dizer(_("La página está llena")); return; }
    int id = n->id;
    cuadro_t *u = cuadro_por_id(ult_f->id, NULL);        /* pag_nuevo_cuadro pudo mover la memoria */
    *n = *u;
    n->id = id; n->sel = false; n->sig = 0; n->x = u->x; n->y = u->y;
    u->sig = n->id;
    cur = donde + 1;
    sel_limpiar();
    n->sel = true;
    sel_cambio();
    commit(_("Continuar en un cuadro nuevo"));
}

/* ------------------------------------------------------------ páginas y maestras */
static void vista_centrar_pagina(int k)
{
    int px, py;
    pag_pos(k, &px, &py);
    edvista_centrar(&vs, px + D.ancho / 2, py + D.alto / 2);
}
static void log_vista(void) { registrar("quati: vista zoom %d origen %d %d\n", vs.zoom, vs.x + vs.ox, vs.y + vs.oy); }
static void ajustar_pagina(void)
{
    int w = D.ancho + (D.doble && !en_maestra ? D.ancho : 0) + 200, h = D.alto + 200;
    int z = vs.l * 1000 / w, z2 = vs.a * 1000 / h;
    if (z2 < z) z = z2;
    vs.zoom = limitar_i(z, EDVISTA_ZOOM_MIN, 8000);
    int px, py;
    pag_pos(cur, &px, &py);
    edvista_centrar(&vs, px + (D.doble && !en_maestra ? (cur % 2 ? D.ancho : D.ancho / 2) : D.ancho / 2), py + D.alto / 2);
    log_vista();
}
static void ir_pagina(int k)
{
    if (k < 0 || k >= n_vista()) return;
    cur = k;
    vista_centrar_pagina(k);
    sync_sel(); cargar_inspetor();
}
static void pagina_nueva(bool duplicar)
{
    if (en_maestra) {
        if (D.nmae >= MAXMAE || !pag_iniciar(&D.mae[D.nmae], "")) return;
        formatar_texto(D.mae[D.nmae].nombre, sizeof D.mae[D.nmae].nombre, "%s %d", _("Maestra"), D.nmae + 1);
        D.nmae++; cur = D.nmae - 1;
        commit(_("Maestra nueva"));
        return;
    }
    if (D.npag >= MAXP) { dizer(_("No caben más páginas")); return; }
    int dst = cur + 1;
    pagina_t nueva;
    if (!pag_iniciar(&nueva, "")) return;
    nueva.maestra = D.pag[cur].maestra;
    if (duplicar) {
        pagina_t *o = &D.pag[cur];
        for (int i = 0; i < o->n; i++) {
            cuadro_t *c = pag_nuevo_cuadro(&nueva);
            if (!c) break;
            int id = c->id;
            *c = o->c[i];
            c->id = id; c->sel = false; c->sig = 0; c->grupo = 0;
            if (!clonar_historia(c)) { nueva.n--; break; }
        }
    }
    for (int k = D.npag; k > dst; k--) D.pag[k] = D.pag[k - 1];
    D.pag[dst] = nueva;
    D.npag++;
    for (int k = 0; k < D.npag; k++) if (D.pag[k].nombre[0] == 0 || (D.pag[k].nombre[0] >= '0' && D.pag[k].nombre[0] <= '9')) formatar_texto(D.pag[k].nombre, sizeof D.pag[k].nombre, "%d", k + 1);
    cur = dst;
    vista_centrar_pagina(cur);
    sel_cambio();
    commit(duplicar ? _("Duplicar la página") : _("Página nueva"));
}
static void pagina_borrar(void)
{
    if (en_maestra) {
        if (D.nmae == 0) return;
        for (int k = 0; k < D.npag; k++) { if (D.pag[k].maestra == cur) D.pag[k].maestra = -1; else if (D.pag[k].maestra > cur) D.pag[k].maestra--; }
        pag_liberar(&D.mae[cur]);
        for (int k = cur; k + 1 < D.nmae; k++) D.mae[k] = D.mae[k + 1];
        memset(&D.mae[D.nmae - 1], 0, sizeof D.mae[0]);
        D.nmae--;
        if (D.nmae == 0) { en_maestra = false; cur = 0; } else if (cur >= D.nmae) cur = D.nmae - 1;
        commit(_("Eliminar maestra"));
        return;
    }
    if (D.npag == 1) { dizer(_("Un documento necesita al menos una página")); return; }
    pagina_t *p = &D.pag[cur];
    if (p->n && !confirmar("Quati", _("¿Eliminar la página con todo su contenido?"))) return;
    for (int i = 0; i < p->n; i++) {                       /* los cuadros enlazados que apuntaban a esta página se sueltan */
        for (int k = 0; k < D.npag; k++) for (int j = 0; j < D.pag[k].n; j++) if (D.pag[k].c[j].sig == p->c[i].id) D.pag[k].c[j].sig = p->c[i].sig;
    }
    pag_liberar(p);
    for (int k = cur; k + 1 < D.npag; k++) D.pag[k] = D.pag[k + 1];
    memset(&D.pag[D.npag - 1], 0, sizeof D.pag[0]);
    D.npag--;
    if (cur >= D.npag) cur = D.npag - 1;
    for (int k = 0; k < D.npag; k++) if (D.pag[k].nombre[0] >= '0' && D.pag[k].nombre[0] <= '9') formatar_texto(D.pag[k].nombre, sizeof D.pag[k].nombre, "%d", k + 1);
    sel_cambio();
    commit(_("Eliminar la página"));
}
static void pagina_mover(int dir)
{
    if (en_maestra) return;
    int k = cur + dir;
    if (k < 0 || k >= D.npag) return;
    pagina_t t = D.pag[cur]; D.pag[cur] = D.pag[k]; D.pag[k] = t;
    cur = k;
    for (int q = 0; q < D.npag; q++) if (D.pag[q].nombre[0] >= '0' && D.pag[q].nombre[0] <= '9') formatar_texto(D.pag[q].nombre, sizeof D.pag[q].nombre, "%d", q + 1);
    commit(_("Mover la página"));
}
static void maestra_editar(bool si)
{
    ed_terminar(true);
    sel_limpiar();
    if (si) {
        if (D.nmae == 0) {
            if (!pag_iniciar(&D.mae[0], _("Maestra"))) return;
            D.nmae = 1;
            if (!en_maestra) for (int k = 0; k < D.npag; k++) if (D.pag[k].maestra < 0) D.pag[k].maestra = 0;
        }
        int m = !en_maestra && D.pag[cur].maestra >= 0 ? D.pag[cur].maestra : 0;
        en_maestra = true; cur = m;
    } else { en_maestra = false; if (cur >= D.npag) cur = 0; }
    lay_invalidar();
    ajustar_pagina();
    sel_cambio();
}

/* ------------------------------------------------------------ zoom y vista */
static void zoom_centro(int z) { edvista_zoom(&vs, limitar_i(z, EDVISTA_ZOOM_MIN, 8000), vs.x + vs.l / 2, vs.y + vs.a / 2); }
static void ajustar_ancho(void)
{
    int w = D.ancho + (D.doble && !en_maestra ? D.ancho : 0) + 100;
    vs.zoom = limitar_i(vs.l * 1000 / w, EDVISTA_ZOOM_MIN, 8000);
    int px, py;
    pag_pos(cur, &px, &py);
    edvista_centrar(&vs, D.doble && !en_maestra ? D.ancho : D.ancho / 2, py + (vs.a * 500 / vs.zoom) - 100);
}

/* ------------------------------------------------------------ imanes: guías, márgenes y bordes de la página */
static int snap_a(int v, int tol, bool vertical)         /* v en dmm locales de la página; devuelve el valor con imán (o v) */
{
    int mejor = v, dmin = tol + 1;
    int cand[2 * MAXGUIA + 5], n = 0;
    if (vertical) { for (int i = 0; i < D.ngv; i++) cand[n++] = D.gv[i]; cand[n++] = D.mi; cand[n++] = D.ancho - D.md; cand[n++] = 0; cand[n++] = D.ancho; cand[n++] = D.ancho / 2; }
    else { for (int i = 0; i < D.ngh; i++) cand[n++] = D.gh[i]; cand[n++] = D.mt; cand[n++] = D.alto - D.mb; cand[n++] = 0; cand[n++] = D.alto; cand[n++] = D.alto / 2; }
    for (int i = 0; i < n; i++) { int d = cand[i] > v ? cand[i] - v : v - cand[i]; if (d < dmin) { dmin = d; mejor = cand[i]; } }
    return mejor;
}

/* ------------------------------------------------------------ ficheros y exportación (diálogos) */
static void nombre_con_ext(char *c, int max, const char *ext, const char *defecto)
{
    if (ruta_arch[0]) {
        copia_texto(c, ruta_arch, max);
        char *pto = acha_ultimo_char(c, '.');
        if (pto && !acha_char(pto, '/')) *pto = 0;
        junta_texto(c, ext, max);
    } else formatar_texto(c, max, "/home/%s%s", defecto, ext);
}
static void estado_ok(const char *msg, const char *c) { char t[200]; formatar_texto(t, sizeof t, "%s: %s", msg, c); dizer(t); }

static bool guardar_como(void)
{
    char c[256];
    copia_texto(c, ruta_arch[0] ? ruta_arch : "/home/documento.quati", sizeof c);
    if (!dialogo_guardar(_("Guardar como"), _("Documentos de Quati (*.quati)|*.quati|Todos los archivos (*.*)|*"), c, c, sizeof c) || !c[0]) return false;
    if (!guardar_en(c)) { mensagem("Quati", _("No se ha podido guardar el archivo.")); return false; }
    estado_ok(_("Guardado"), c);
    return true;
}
static bool guardar(void)
{
    if (!ruta_arch[0]) return guardar_como();
    if (!guardar_en(ruta_arch)) { mensagem("Quati", _("No se ha podido guardar el archivo.")); return false; }
    estado_ok(_("Guardado"), ruta_arch);
    return true;
}
static bool pregunta_cambios(void)
{
    if (!sucio) return true;
    if (confirmar("Quati", _("El documento tiene cambios sin guardar.\n¿Guardar antes?"))) return guardar();
    return true;
}
static void doc_reiniciado(void)
{
    res_cache_vaciar(); wa_vaciar(); lay_invalidar();
    cur = 0; en_maestra = false; ed_id = 0; herr = H_SEL;
    historial_reiniciar();
    sel_cambio();
    ajustar_pagina();
}
static void abrir_dialogo(void)
{
    if (!pregunta_cambios()) return;
    char c[256];
    copia_texto(c, "/home/", sizeof c);
    if (!dialogo_abrir(_("Abrir"), _("Documentos de Quati (*.quati)|*.quati|Todos los archivos (*.*)|*"), c, c, sizeof c) || !c[0]) return;
    if (!abrir_en(c)) { mensagem("Quati", _("No se ha podido abrir el archivo.")); return; }
    doc_reiniciado();
}
static void nuevo_documento(void)
{
    if (!pregunta_cambios()) return;
    char t[16] = "0";
    char lista[300] = "";
    for (int i = 0; i < PAPELES_N - 1; i++) { char l[48]; formatar_texto(l, sizeof l, "%d = %s\n", i, PAPELES[i].nombre); junta_texto(lista, l, sizeof lista); }
    if (!pedir_texto(_("Nuevo documento"), lista, t, sizeof t)) return;
    int papel = limitar_i(texto_para_int(t), 0, PAPELES_N - 2);
    bool horiz = confirmar("Quati", _("¿Hoja apaisada (horizontal)?"));
    doc_nuevo_con(papel, horiz, 150);
    ruta_arch[0] = 0; sucio = false;
    doc_reiniciado();
}
static void plantilla_dialogo(void)
{
    if (!pregunta_cambios()) return;
    char lista[500] = "", t[8] = "1";
    for (int i = 0; i < PLANTILLAS_N; i++) { char l[64]; formatar_texto(l, sizeof l, "%d = %s\n", i + 1, _(PLANTILLAS_NOMBRE[i])); junta_texto(lista, l, sizeof lista); }
    if (!pedir_texto(_("Nuevo desde una plantilla"), lista, t, sizeof t)) return;
    int k = limitar_i(texto_para_int(t), 1, PLANTILLAS_N) - 1;
    plantilla_crear(PLANTILLAS[k]);
    ruta_arch[0] = 0; sucio = true;
    doc_reiniciado();
}
static void insertar_imagen(void)
{
    char c[256];
    copia_texto(c, "/home/", sizeof c);
    if (!dialogo_abrir(_("Insertar imagen"), _("Imágenes (*.png;*.jpg;*.jpeg;*.gif;*.bmp)|*.png;*.jpg;*.jpeg;*.gif;*.bmp|Todos los archivos (*.*)|*"), c, c, sizeof c) || !c[0]) return;
    int r = res_desde_archivo(c);
    if (r < 0) { mensagem("Quati", _("No se ha podido leer la imagen.")); return; }
    int iw = D.res[r].ancho, ih = D.res[r].alto;
    int l = D.ancho / 2, a = (int)((long long)l * ih / iw);
    if (a > D.alto / 2) { a = D.alto / 2; l = (int)((long long)a * iw / ih); }
    cuadro_t *n = nuevo_cuadro_en(Q_IMAGEN, (D.ancho - l) / 2, (D.alto - a) / 3, l, a);
    if (!n) return;
    n->res = r; n->sub = AJ_AJUSTAR;
    sel_cambio();
    commit(_("Insertar imagen"));
}
/* Insertar > Formas, Iconos o Imágenes prediseñadas: elige en la galería común (D538) y deja el elemento en el centro de la página. */
static void insertar_galeria(int accion)
{
    const char *bibs = accion == A_GAL_FORMAS ? "formas,flujo,uml,bpmn,red,plano,electrico,organigrama,mapas" : accion == A_GAL_ICONOS ? "tabler,lucide,material" : "clipart";
    const char *tit = accion == A_GAL_FORMAS ? _("Insertar formas") : accion == A_GAL_ICONOS ? _("Insertar iconos") : _("Insertar imágenes prediseñadas");
    char id[48];
    if (!gal_dialogo(tit, bibs, col_relleno_def, col_linea_def, id, sizeof id)) return;
    const gal_item_t *it = gal_por_id(id);
    if (!it) return;
    int l, a;
    gal_ajustar(it, D.ancho / 3, D.alto / 3, &l, &a);
    cuadro_t *n = nuevo_cuadro_en(Q_GAL, (D.ancho - l) / 2, (D.alto - a) / 3, l, a);
    if (!n) return;
    copia_texto(n->wtxt, id, sizeof n->wtxt);
    registrar("quati: galeria %s en cuadro %d\n", id, n->id);
    sel_cambio();
    commit(_("Insertar de la galería"));
}
/* Enseña lo que encontró el comprobador previo; con confirmar = true pregunta si se exporta igual. Devuelve false si se cancela. */
static bool preflight_dialogo(int pdfx, const opc_pdf_t *o, bool confirmar_export)
{
    pf_msg_t msgs[PF_MAX];
    int nm = preflight(pdfx, o, msgs);
    int ne = pf_errores(msgs, nm), na = 0;
    for (int i = 0; i < nm; i++) if (msgs[i].nivel == PF_AVISO) na++;
    char txt[1500];
    formatar_texto(txt, sizeof txt, "%s %s: %d %s, %d %s.\n", _("Comprobación previa para"), pdfx == PDFW_X4 ? "PDF/X-4" : pdfx == PDFW_X1A ? "PDF/X-1a" : "PDF", ne, _("errores"), na, _("avisos"));
    int puestos = 0;
    for (int nivel = PF_ERROR; nivel >= PF_INFO && puestos < 6; nivel--)
        for (int i = 0; i < nm && puestos < 6; i++) {
            if (msgs[i].nivel != nivel) continue;
            char l[240];
            formatar_texto(l, sizeof l, "- %s: %s\n", nivel == PF_ERROR ? _("ERROR") : nivel == PF_AVISO ? _("Aviso") : _("Nota"), msgs[i].txt);
            junta_texto(txt, l, sizeof txt);
            puestos++;
        }
    if (nm > puestos) { char l[60]; formatar_texto(l, sizeof l, "(+%d)", nm - puestos); junta_texto(txt, l, sizeof txt); }
    if (!confirmar_export) { mensagem("Quati", txt); return true; }
    if (nm == 0) return true;
    const char *botones[2] = { ne ? _("Exportar igualmente") : _("Exportar"), _("Cancelar") };
    return dialogo_opciones(_("Comprobación previa (preflight)"), txt, botones, 2, NULL, NULL) == 0;
}
/* El perfil de PDF/X que se quiere: 0 normal, 1 X-4, 2 X-1a; -1 = cancelado. */
static int perfil_dialogo(bool *sobre, bool con_normal)
{
    const char *botones[4] = { "PDF/X-4", "PDF/X-1a", _("PDF normal"), _("Cancelar") };
    const char *bt3[3] = { "PDF/X-4", "PDF/X-1a", _("Cancelar") };
    bool marca = false;
    int r = con_normal ? dialogo_opciones(_("Perfil de imprenta"), _("PDF/X-4: color RGB con perfil y transparencia (el de serie hoy).\nPDF/X-1a: solo CMYK y sin transparencia (la imprenta más exigente)."), botones, 4, _("Sobreimprimir el texto en negro (X-1a)"), &marca)
                         : dialogo_opciones(_("Perfil de imprenta"), _("PDF/X-4: color RGB con perfil y transparencia.\nPDF/X-1a: solo CMYK y sin transparencia."), bt3, 3, NULL, NULL);
    if (sobre) *sobre = marca;
    if (r < 0 || (con_normal ? r == 3 : r == 2)) return -1;
    return r == 0 ? PDFW_X4 : r == 1 ? PDFW_X1A : PDFW_X_NINGUNO;
}
/* Comprueba un PDF ya escrito (el fichero, no el documento). silencioso: solo habla si hay errores. */
static void comprobar_pdf_dialogo(const char *ruta, int perfil, bool silencioso)
{
    pf_msg_t msgs[PF_MAX];
    int nm = pdf_comprobar_archivo(ruta, perfil, msgs);
    char txt[1600];
    int ne = pf_errores(msgs, nm);
    if (silencioso && ne == 0) return;
    txt[0] = 0;
    for (int i = 0; i < nm && i < 14; i++) {
        char l[240];
        formatar_texto(l, sizeof l, "- %s: %s\n", msgs[i].nivel == PF_ERROR ? _("ERROR") : msgs[i].nivel == PF_AVISO ? _("Aviso") : _("Nota"), msgs[i].txt);
        junta_texto(txt, l, sizeof txt);
    }
    if (nm == 0) copia_texto(txt, _("El PDF cumple la comprobación de estructura, fuentes y perfil."), sizeof txt);
    mensagem(ne ? _("El PDF escrito tiene errores") : "Quati", txt);
}
static void comprobar_pdf_menu(void)
{
    char c[256] = "";
    if (!dialogo_abrir(_("PDF a comprobar"), _("Documento PDF (*.pdf)|*.pdf"), c, c, sizeof c) || !c[0]) return;
    int perfil = perfil_dialogo(NULL, true);
    if (perfil < 0) return;
    comprobar_pdf_dialogo(c, perfil, false);
}
static uint8_t *icc_propio;     /* perfil ICC leído de un archivo; vive hasta que se sale */
static void exportar_pdf_dialogo(bool imprenta)
{
    char c[256];
    nombre_con_ext(c, sizeof c, ".pdf", "documento");
    opc_pdf_t o;
    memset(&o, 0, sizeof o);
    if (imprenta) {
        char t[16];
        formatar_texto(t, sizeof t, "%d", D.sangrado ? D.sangrado / 10 : 3);
        if (!pedir_texto(_("Exportar a PDF para imprenta"), _("Sangrado en milímetros (0 = ninguno):"), t, sizeof t)) return;
        int mm = limitar_i(texto_para_int(t), 0, 20);
        if (mm != D.sangrado / 10) { D.sangrado = mm * 10; commit(_("Sangrado")); }
        o.sangrado = mm > 0;
        o.marcas = confirmar("Quati", _("¿Añadir marcas de corte?"));
        int pf = perfil_dialogo(&o.sobre, true);
        if (pf < 0) return;
        o.pdfx = pf;
        if (o.pdfx == PDFW_X1A) {                                  /* límite de tinta total y negro enriquecido (D537) */
            char t[40];
            formatar_texto(t, sizeof t, "%d", 300);
            if (!pedir_texto(_("Límite de tinta total"), _("Suma máxima de C+M+Y+K en %. Añade «r» para el negro enriquecido (por ejemplo, 280 r):"), t, sizeof t)) return;
            o.tac = limitar_i(texto_para_int(t), 100, 400);
            for (const char *z = t; *z; z++) if (*z == 'r' || *z == 'R') o.rico = true;
        }
        if (o.pdfx) {
            char ruta[200] = "";
            if (!pedir_texto(_("Perfil ICC de salida"), _("Ruta de un perfil ICC CMYK (por ejemplo, el FOGRA39 de tu imprenta). Vacío = el de Quati:"), ruta, sizeof ruta)) return;
            if (ruta[0]) {
                int ni;
                libera(icc_propio);
                icc_propio = leer_archivo_bytes(ruta, &ni);
                if (!icc_propio || ni < 128) { mensagem("Quati", _("No se ha podido leer el perfil ICC.")); return; }
                o.icc = icc_propio; o.n_icc = ni;
                copia_texto(o.cond_id, "Custom", sizeof o.cond_id);
                if (!pedir_texto(_("Perfil ICC de salida"), _("Identificador de la condición de impresión (por ejemplo, FOGRA39; «Custom» si no está registrada):"), o.cond_id, sizeof o.cond_id)) return;
            }
            if (!preflight_dialogo(o.pdfx, &o, true)) return;
        }
    }
    if (!dialogo_guardar(_("Exportar a PDF"), _("Documento PDF (*.pdf)|*.pdf"), c, c, sizeof c) || !c[0]) return;
    ed_terminar(true);
    if (exportar_pdf(c, &o) != 0) mensagem("Quati", _("No se ha podido exportar el PDF."));
    else {
        estado_ok(o.pdfx == PDFW_X4 ? "PDF/X-4" : o.pdfx == PDFW_X1A ? "PDF/X-1a" : _("Exportado"), c);
        if (o.pdfx) comprobar_pdf_dialogo(c, o.pdfx, true);
    }
}
static void preflight_menu(void)
{
    int pf = perfil_dialogo(NULL, false);
    if (pf < 0) return;
    opc_pdf_t o;
    memset(&o, 0, sizeof o);
    o.sangrado = D.sangrado > 0; o.pdfx = pf;
    preflight_dialogo(pf, &o, false);
}
static void exportar_png_dialogo(void)
{
    char c[256];
    nombre_con_ext(c, sizeof c, ".png", "pagina");
    if (!dialogo_guardar(_("Exportar la página a PNG"), _("Imagen PNG (*.png)|*.png"), c, c, sizeof c) || !c[0]) return;
    ed_terminar(true);
    if (en_maestra || exportar_png(c, cur + 1, 150) != 0) mensagem("Quati", _("No se ha podido exportar la imagen."));
    else estado_ok(_("Exportado"), c);
}
static void imprimir_dialogo(void)
{
    /* Gancho para la impresión (IPP Everywhere, otra fase): hoy no hay impresoras y se ofrece el PDF, que es lo que recibirá la impresora. */
    if (confirmar("Quati", _("Todavía no hay impresoras configuradas.\n¿Exportar el documento a PDF para imprimirlo desde otro equipo?"))) exportar_pdf_dialogo(false);
}
/* Combinar correspondencia: un CSV, o un libro de Macaco que se convierte a CSV con «macaco --convertir». */
static void combinar_dialogo(void)
{
    char c[256];
    copia_texto(c, "/home/", sizeof c);
    if (!dialogo_abrir(_("Datos para combinar"), _("Datos (*.csv;*.mxs)|*.csv;*.mxs|Todos los archivos (*.*)|*"), c, c, sizeof c) || !c[0]) return;
    datos_t dt;
    if (!datos_desde_archivo(c, &dt)) { mensagem("Quati", _("No se han podido leer los datos.")); return; }
    const char *botones[3] = { _("Una copia por registro"), _("Varios por hoja"), _("Cancelar") };
    int r = dialogo_opciones(_("Combinar correspondencia"), _("Los campos {{nombre}} del documento se rellenan con las columnas de los datos.\n¿Cómo se reparten los registros?"), botones, 3, NULL, NULL);
    if (r < 0 || r >= 2) { datos_liberar(&dt); return; }
    char pdf[256];
    nombre_con_ext(pdf, sizeof pdf, "-combinado.pdf", "combinado");
    if (!dialogo_guardar(_("Guardar el PDF combinado"), _("Documento PDF (*.pdf)|*.pdf"), pdf, pdf, sizeof pdf) || !pdf[0]) { datos_liberar(&dt); return; }
    ed_terminar(true);
    opc_pdf_t o = { false, D.sangrado > 0, 0, 0 };
    int np = 0, v = combinar_pdf(&dt, r == 1, &o, pdf, &np);
    datos_liberar(&dt);
    if (v < 0) { mensagem("Quati", _("No se ha podido combinar.")); return; }
    char t[160];
    formatar_texto(t, sizeof t, "%s: %d %s, %d %s", _("Combinado"), v, _("variantes"), np, _("páginas"));
    dizer(t);
    registrar("quati: combinado %d variantes %d paginas\n", v, np);
}

/* ------------------------------------------------------------ inspector */
enum { PR_PAG_SEC, PR_PAG_NOMBRE, PR_PAG_PAPEL, PR_PAG_ORIENT, PR_PAG_MT, PR_PAG_MB, PR_PAG_MI, PR_PAG_MD, PR_PAG_SANG, PR_PAG_DOBLE, PR_PAG_MAE, PR_PAG_REJ,
       PR_DOC_SEC, PR_DOC_TITULO, PR_DOC_AUTOR,
       PR_C_SEC, PR_X, PR_Y, PR_L, PR_A, PR_ROT, PR_EST_SEC, PR_RELLENO, PR_LINEA, PR_GROSOR, PR_GUIONES,
       PR_T_SEC, PR_T_COLS, PR_T_CANAL, PR_T_MARGEN, PR_T_ALIN, PR_T_INTER,
       PR_P_SEC, PR_P_SI, PR_P_S1, PR_P_SD, PR_P_ANTES, PR_P_DESP, PR_P_LISTA, PR_P_NIVEL, PR_P_ESTILO, PR_P_CESTILO,
       PR_I_SEC, PR_I_AJUSTE, PR_I_RECORTE_X, PR_I_RECORTE_Y,
       PR_F_SEC, PR_F_FORMA, PR_W_SEC, PR_W_TEXTO, PR_W_ESTILO, PR_TB_SEC, PR_TB_FILAS, PR_TB_COLS, PR_TB_CUERPO, PR_TB_CAB };
static const char *wa_nombres[WORDART_ESTILOS];
static const char *mae_nombres[MAXMAE + 1];
static char papel_nombres_buf[PAPELES_N][40];
static const char *papel_nombres[PAPELES_N];
static const char *const ORIENT[2] = { N_("Vertical"), N_("Horizontal") };

static int papel_de_hoja(void)
{
    for (int i = 0; i < PAPELES_N - 1; i++)
        if ((D.ancho == PAPELES[i].l && D.alto == PAPELES[i].a) || (D.ancho == PAPELES[i].a && D.alto == PAPELES[i].l)) return i;
    return PAPELES_N - 1;
}
static void cargar_inspetor(void)
{
    cargando_ins = true;
    int n = 0, ns = n_sel();
    cuadro_t *c1 = sel_primero();
    for (int i = 0; i < PAPELES_N; i++) { copia_texto(papel_nombres_buf[i], PAPELES[i].nombre, sizeof papel_nombres_buf[i]); papel_nombres[i] = papel_nombres_buf[i]; }
    for (int i = 0; i < WORDART_ESTILOS; i++) wa_nombres[i] = wordart_nome(i);
    if (ns == 0) {
        pagina_t *p = P();
        prop_id[n] = PR_PAG_SEC; inspetor_secao(&props[n++], en_maestra ? N_("Página maestra") : N_("Página"), true);
        prop_id[n] = PR_PAG_NOMBRE; inspetor_texto(&props[n++], N_("Nombre"), p->nombre);
        prop_id[n] = PR_PAG_PAPEL; inspetor_enum(&props[n++], N_("Papel"), papel_de_hoja(), papel_nombres, PAPELES_N);
        prop_id[n] = PR_PAG_ORIENT; inspetor_enum(&props[n++], N_("Orientación"), D.ancho > D.alto ? 1 : 0, ORIENT, 2);
        prop_id[n] = PR_PAG_MT; inspetor_fixo(&props[n++], N_("Margen sup. mm"), D.mt, 1, 0, 1000, 5);
        prop_id[n] = PR_PAG_MB; inspetor_fixo(&props[n++], N_("Margen inf. mm"), D.mb, 1, 0, 1000, 5);
        prop_id[n] = PR_PAG_MI; inspetor_fixo(&props[n++], N_("Margen izq. mm"), D.mi, 1, 0, 1000, 5);
        prop_id[n] = PR_PAG_MD; inspetor_fixo(&props[n++], N_("Margen der. mm"), D.md, 1, 0, 1000, 5);
        prop_id[n] = PR_PAG_SANG; inspetor_fixo(&props[n++], N_("Sangrado mm"), D.sangrado, 1, 0, 200, 5);
        prop_id[n] = PR_PAG_DOBLE; inspetor_bool(&props[n++], N_("Dos páginas"), D.doble);
        if (!en_maestra) {
            mae_nombres[0] = _("(ninguna)");
            for (int i = 0; i < D.nmae; i++) mae_nombres[i + 1] = D.mae[i].nombre;
            prop_id[n] = PR_PAG_MAE; inspetor_enum(&props[n++], N_("Maestra"), p->maestra + 1, mae_nombres, D.nmae + 1);
        }
        prop_id[n] = PR_PAG_REJ; inspetor_fixo(&props[n++], N_("Retícula mm"), vs.grade, 1, 0, 500, 5);
        prop_id[n] = PR_DOC_SEC; inspetor_secao(&props[n++], N_("Documento"), false);
        prop_id[n] = PR_DOC_TITULO; inspetor_texto(&props[n++], N_("Título"), D.titulo);
        prop_id[n] = PR_DOC_AUTOR; inspetor_texto(&props[n++], N_("Autor"), D.autor);
    } else {
        prop_id[n] = PR_C_SEC; inspetor_secao(&props[n++], N_("Cuadro"), true);
        if (ns == 1) {
            prop_id[n] = PR_X; inspetor_fixo(&props[n++], N_("X mm"), c1->x, 1, -20000, 20000, 5);
            prop_id[n] = PR_Y; inspetor_fixo(&props[n++], N_("Y mm"), c1->y, 1, -20000, 20000, 5);
            prop_id[n] = PR_L; inspetor_fixo(&props[n++], N_("Ancho mm"), c1->l, 1, 1, 20000, 5);
            prop_id[n] = PR_A; inspetor_fixo(&props[n++], N_("Alto mm"), c1->a, 1, 0, 20000, 5);
            prop_id[n] = PR_ROT; inspetor_int(&props[n++], N_("Giro grados"), c1->rot, 0, 359, 5);
        }
        prop_id[n] = PR_EST_SEC; inspetor_secao(&props[n++], N_("Estilo"), true);
        prop_id[n] = PR_RELLENO; inspetor_cor(&props[n++], N_("Relleno"), c1->relleno, true);
        prop_id[n] = PR_LINEA; inspetor_cor(&props[n++], N_("Línea"), c1->linea, true);
        prop_id[n] = PR_GROSOR; inspetor_fixo(&props[n++], N_("Grosor mm"), c1->grosor, 1, 0, 200, 1);
        prop_id[n] = PR_GUIONES; inspetor_enum(&props[n++], N_("Trazo"), c1->guiones, DASHES, 3);
        if (ns == 1) switch (c1->tipo) {
        case Q_TEXTO:
            prop_id[n] = PR_T_SEC; inspetor_secao(&props[n++], N_("Texto"), true);
            prop_id[n] = PR_T_COLS; inspetor_int(&props[n++], N_("Columnas"), c1->cols, 1, COLS_MAX, 1);
            prop_id[n] = PR_T_CANAL; inspetor_fixo(&props[n++], N_("Canal mm"), c1->canal, 1, 0, 500, 5);
            prop_id[n] = PR_T_MARGEN; inspetor_fixo(&props[n++], N_("Margen mm"), c1->margen, 1, 0, 500, 5);
            prop_id[n] = PR_T_ALIN; inspetor_enum(&props[n++], N_("Alineación"), c1->his >= 0 ? D.his[c1->his].alin : 0, ALINS, 4);
            prop_id[n] = PR_T_INTER; inspetor_int(&props[n++], N_("Interlineado %"), c1->his >= 0 ? D.his[c1->his].inter : 100, 60, 300, 5);
            if (c1->his >= 0) {                                                  /* formato del párrafo del cursor (o del primero) */
                par_t pa = par_actual();
                prop_id[n] = PR_P_SEC; inspetor_secao(&props[n++], N_("Párrafo"), true);
                prop_id[n] = PR_P_SI; inspetor_fixo(&props[n++], N_("Sangría izq. mm"), pa.sangi, 1, 0, 400, 5);
                prop_id[n] = PR_P_S1; inspetor_fixo(&props[n++], N_("Primera línea mm"), pa.sang1, 1, -200, 200, 5);
                prop_id[n] = PR_P_SD; inspetor_fixo(&props[n++], N_("Sangría der. mm"), pa.sangd, 1, 0, 400, 5);
                prop_id[n] = PR_P_ANTES; inspetor_fixo(&props[n++], N_("Antes mm"), pa.antes, 1, 0, 200, 5);
                prop_id[n] = PR_P_DESP; inspetor_fixo(&props[n++], N_("Después mm"), pa.desp, 1, 0, 200, 5);
                prop_id[n] = PR_P_LISTA; inspetor_enum(&props[n++], N_("Viñetas"), pa.lista, LISTAS, LI_N);
                prop_id[n] = PR_P_NIVEL; inspetor_int(&props[n++], N_("Nivel"), pa.nivel, 0, 3, 1);
                est_nombres_cargar();
                prop_id[n] = PR_P_ESTILO; inspetor_enum(&props[n++], N_("Estilo de párrafo"), pa.estilo, pest_nombres, D.npest + 1);
                prop_id[n] = PR_P_CESTILO; inspetor_enum(&props[n++], N_("Estilo de carácter"), 0, cest_nombres, D.ncest + 1);
            }
            break;
        case Q_IMAGEN:
            prop_id[n] = PR_I_SEC; inspetor_secao(&props[n++], N_("Imagen"), true);
            prop_id[n] = PR_I_AJUSTE; inspetor_enum(&props[n++], N_("Ajuste"), c1->sub, AJUSTES, 3);
            prop_id[n] = PR_I_RECORTE_X; inspetor_int(&props[n++], N_("Recorte x %"), c1->rx / 10, 0, 90, 1);
            prop_id[n] = PR_I_RECORTE_Y; inspetor_int(&props[n++], N_("Recorte y %"), c1->ry / 10, 0, 90, 1);
            break;
        case Q_FORMA:
            prop_id[n] = PR_F_SEC; inspetor_secao(&props[n++], N_("Forma"), true);
            prop_id[n] = PR_F_FORMA; inspetor_enum(&props[n++], N_("Tipo"), c1->sub, FORMAS, F_N);
            break;
        case Q_WORDART:
            prop_id[n] = PR_W_SEC; inspetor_secao(&props[n++], N_("WordArt"), true);
            prop_id[n] = PR_W_TEXTO; inspetor_texto(&props[n++], N_("Texto"), c1->wtxt);
            prop_id[n] = PR_W_ESTILO; inspetor_enum(&props[n++], N_("Estilo"), c1->west, wa_nombres, WORDART_ESTILOS);
            break;
        case Q_TABLA:
            prop_id[n] = PR_TB_SEC; inspetor_secao(&props[n++], N_("Tabla"), true);
            prop_id[n] = PR_TB_FILAS; inspetor_int(&props[n++], N_("Filas"), c1->nf, 1, 12, 1);
            prop_id[n] = PR_TB_COLS; inspetor_int(&props[n++], N_("Columnas"), c1->nc, 1, 8, 1);
            prop_id[n] = PR_TB_CUERPO; inspetor_int(&props[n++], N_("Cuerpo pt"), c1->tam, 6, 48, 1);
            prop_id[n] = PR_TB_CAB; inspetor_bool(&props[n++], N_("Fila de títulos"), c1->cabecera);
            break;
        default: break;
        }
    }
    ins.p = props; ins.n = n;
    if (ins.topo > 0) ins.topo = 0;
    cargando_ins = false;
    formato_actualizar();
}

static void tabla_reajustar(cuadro_t *c)          /* cambia filas o columnas: se rehace el texto de las celdas conservando lo que quepa */
{
    char nuevo[TXT_TABLA] = "";
    const char *p = c->celdas;
    for (int r = 0; r < c->nf; r++) {
        for (int k = 0; k < c->nc; k++) {
            char cel[120] = "";
            if (*p) {
                const char *ini = p;
                while (*p && *p != '\t' && *p != '\n') p++;
                int n = (int)(p - ini);
                if (n > 119) n = 119;
                memcpy(cel, ini, (size_t)n); cel[n] = 0;
                if (*p == '\t') p++;
                else if (*p == '\n') { p++; if (k + 1 < c->nc) { /* fila corta: se completa vacía */ } }
            }
            junta_texto(nuevo, cel, sizeof nuevo);
            junta_texto(nuevo, k + 1 < c->nc ? "\t" : r + 1 < c->nf ? "\n" : "", sizeof nuevo);
        }
    }
    copia_texto(c->celdas, nuevo, sizeof c->celdas);
}

static void ins_mudou(void *ctx, inspetor_t *s, int i)
{
    (void)ctx; (void)s;
    if (cargando_ins || i < 0) return;
    pagina_t *p = P();
    ins_prop_t *q = &props[i];
    const char *nombre = _("Propiedad");
    bool geometria = false;
    switch (prop_id[i]) {
    case PR_P_SI: case PR_P_S1: case PR_P_SD: case PR_P_ANTES: case PR_P_DESP: case PR_P_LISTA: case PR_P_NIVEL: {
        int v = q->valor;
        par_aplicar(f_campo, prop_id[i] - PR_P_SI, &v);
        nombre = _("Párrafo");
        break;
    }
    case PR_P_ESTILO: if (q->valor > 0) aplicar_pestilo(q->valor - 1); return;
    case PR_P_CESTILO: if (q->valor > 0) aplicar_cestilo(q->valor - 1); return;
    case PR_PAG_NOMBRE: copia_texto(p->nombre, q->texto, sizeof p->nombre); nombre = _("Nombre de la página"); break;
    case PR_PAG_PAPEL: case PR_PAG_ORIENT: {
        int papel = prop_id[i] == PR_PAG_PAPEL ? q->valor : papel_de_hoja();
        bool horiz = prop_id[i] == PR_PAG_ORIENT ? q->valor == 1 : D.ancho > D.alto;
        if (papel < PAPELES_N - 1) doc_param(papel, horiz);
        else if (horiz != (D.ancho > D.alto)) { int t = D.ancho; D.ancho = D.alto; D.alto = t; }
        nombre = _("Tamaño de la hoja");
        break;
    }
    case PR_PAG_MT: D.mt = q->valor; nombre = _("Márgenes"); break;
    case PR_PAG_MB: D.mb = q->valor; nombre = _("Márgenes"); break;
    case PR_PAG_MI: D.mi = q->valor; nombre = _("Márgenes"); break;
    case PR_PAG_MD: D.md = q->valor; nombre = _("Márgenes"); break;
    case PR_PAG_SANG: D.sangrado = q->valor; nombre = _("Sangrado"); break;
    case PR_PAG_DOBLE: D.doble = q->valor != 0; nombre = _("Dos páginas"); break;
    case PR_PAG_MAE: if (!en_maestra) p->maestra = q->valor - 1; nombre = _("Aplicar maestra"); break;
    case PR_PAG_REJ: vs.grade = q->valor; return;
    case PR_DOC_TITULO: copia_texto(D.titulo, q->texto, sizeof D.titulo); nombre = _("Título"); break;
    case PR_DOC_AUTOR: copia_texto(D.autor, q->texto, sizeof D.autor); nombre = _("Autor"); break;
    default: {
        for (int k = 0; k < p->n; k++) {
            cuadro_t *c = &p->c[k];
            if (!c->sel) continue;
            switch (prop_id[i]) {
            case PR_X: c->x = q->valor; geometria = true; break;
            case PR_Y: c->y = q->valor; geometria = true; break;
            case PR_L: c->l = q->valor; geometria = true; break;
            case PR_A: c->a = q->valor; geometria = true; break;
            case PR_ROT: c->rot = q->valor; geometria = true; break;
            case PR_RELLENO: c->relleno = (uint32_t)q->valor; break;
            case PR_LINEA: c->linea = (uint32_t)q->valor; break;
            case PR_GROSOR: c->grosor = q->valor; break;
            case PR_GUIONES: c->guiones = q->valor; break;
            case PR_T_COLS: c->cols = q->valor; break;
            case PR_T_CANAL: c->canal = q->valor; break;
            case PR_T_MARGEN: c->margen = q->valor; break;
            case PR_T_ALIN: if (c->his >= 0) { D.his[c->his].alin = q->valor; for (int kp = 0; kp < D.his[c->his].npar; kp++) D.his[c->his].par[kp].alin1 = 0; } break;
            case PR_T_INTER: if (c->his >= 0) { D.his[c->his].inter = q->valor; for (int kp = 0; kp < D.his[c->his].npar; kp++) D.his[c->his].par[kp].inter = 0; } break;
            case PR_I_AJUSTE: c->sub = q->valor; break;
            case PR_I_RECORTE_X: c->rx = q->valor * 10; c->rl = 1000 - c->rx; break;
            case PR_I_RECORTE_Y: c->ry = q->valor * 10; c->ra = 1000 - c->ry; break;
            case PR_F_FORMA: c->sub = q->valor; break;
            case PR_W_TEXTO: copia_texto(c->wtxt, q->texto, sizeof c->wtxt); break;
            case PR_W_ESTILO: c->west = q->valor; wordart_padrao(c->west, &c->wfam, &c->wsty); break;
            case PR_TB_FILAS: c->nf = q->valor; tabla_reajustar(c); break;
            case PR_TB_COLS: c->nc = q->valor; tabla_reajustar(c); break;
            case PR_TB_CUERPO: c->tam = q->valor; break;
            case PR_TB_CAB: c->cabecera = q->valor != 0; break;
            default: return;
            }
        }
        if (geometria) sync_sel();
        break;
    }
    }
    registrar("quati: propiedad %d valor %d\n", prop_id[i], q->valor);
    commit(nombre);
}

/* ------------------------------------------------------------ acierto y geometría de un cuadro */
static bool en_cuadro(const cuadro_t *c, int lx, int ly, int tol)
{
    int px = lx, py = ly;
    if (c->rot % 360) {                                      /* se lleva el punto al plano sin girar */
        int cx = c->x + c->l / 2, cy = c->y + c->a / 2, ux = lx - cx, uy = ly - cy;
        int s = qsen(c->rot), co = qsen(c->rot + 90);
        px = cx + (ux * co + uy * s) / 1000; py = cy + (-ux * s + uy * co) / 1000;
    }
    if (c->tipo == Q_LINEA) {
        long long x0 = c->x, y0 = c->sub ? c->y + c->a : c->y, x1 = c->x + c->l, y1 = c->sub ? c->y : c->y + c->a;
        long long dx = x1 - x0, dy = y1 - y0, d2 = dx * dx + dy * dy;
        long long t = d2 ? ((px - x0) * dx + (py - y0) * dy) * 1000 / d2 : 0;
        if (t < 0) t = 0;
        if (t > 1000) t = 1000;
        long long qx = x0 + dx * t / 1000 - px, qy = y0 + dy * t / 1000 - py;
        long long lim = tol + c->grosor / 2 + 4;
        return qx * qx + qy * qy <= lim * lim;
    }
    return px >= c->x - tol && py >= c->y - tol && px <= c->x + c->l + tol && py <= c->y + c->a + tol;
}
static int cb_acertar(void *ctx, int wx, int wy)
{
    (void)ctx;
    int tol = 3000 / vs.zoom;
    if (tol < 1) tol = 1;
    for (int dd = 0; dd < n_vista(); dd++) {
        int k = (cur + dd) % n_vista();                     /* la página actual primero */
        pagina_t *p = PG(k);
        int px, py;
        pag_pos(k, &px, &py);
        for (int i = p->n - 1; i >= 0; i--) if (en_cuadro(&p->c[i], wx - px, wy - py, 0) || (p->c[i].sel && en_cuadro(&p->c[i], wx - px, wy - py, tol))) return p->c[i].id;
    }
    return -1;
}

/* ------------------------------------------------------------ dibujo del lienzo */
static void px_rect_linea(rd_t *r, int x0, int y0, int x1, int y1, uint32_t c)         /* línea fina de 1 px (solo horizontales y verticales) */
{
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) rd_pix(r, x, y, c, 255);
}
static void punto_de_cuadro(const cuadro_t *c, int k, int tx, int ty, int *wx, int *wy)    /* de twips del cuadro a dmm del mundo (con giro) */
{
    int px, py;
    pag_pos(k, &px, &py);
    int lx = c->x + tw_dmm(tx), ly = c->y + tw_dmm(ty);
    if (c->rot % 360) {
        int cx = c->x + c->l / 2, cy = c->y + c->a / 2, ux = lx - cx, uy = ly - cy;
        int s = qsen(c->rot), co = qsen(c->rot + 90);
        lx = cx + (ux * co - uy * s) / 1000; ly = cy + (ux * s + uy * co) / 1000;
    }
    *wx = px + lx; *wy = py + ly;
}
static void cb_desenhar(void *ctx, jan_t *j, edvista_t *v)
{
    (void)ctx;
    lay_todo();
    rd_t r;
    for (int k = 0; k < n_vista(); k++) {
        int px, py, sx, sy;
        pag_pos(k, &px, &py);
        edvista_para_tela(v, px, py, &sx, &sy);
        int sl = D.ancho * v->zoom / 1000, sa = D.alto * v->zoom / 1000;
        if (sx > v->x + v->l || sy > v->y + v->a || sx + sl < v->x || sy + sa < v->y) continue;
        edvista_ret(j, v, px + 20, py + 20, D.ancho, D.alto, 0x8A8A8A);              /* sombra */
        edvista_ret(j, v, px, py, D.ancho, D.alto, 0xFFFFFF);
        memset(&r, 0, sizeof r);
        r.px = j->px; r.stride = j->larg; r.cx0 = v->x; r.cy0 = v->y; r.cx1 = v->x + v->l; r.cy1 = v->y + v->a;
        if (r.cx1 > j->larg) r.cx1 = j->larg;
        if (r.cy1 > j->alt) r.cy1 = j->alt;
        r.ox = sx; r.oy = sy; r.zoom = v->zoom;
        sink_t s = rd_sink(&r);
        if (en_maestra) dib_maestra(&s, k); else dib_pagina(&s, k, true);
        if (mostrar_rejilla && v->grade > 0 && v->grade * v->zoom / 1000 >= 5)
            for (int gy = 0; gy <= D.alto; gy += v->grade) for (int gx = 0; gx <= D.ancho; gx += v->grade) {
                int dx = sx + gx * v->zoom / 1000, dy = sy + gy * v->zoom / 1000;
                rd_pix(&r, dx, dy, 0xFF9AA5B1, 255);
            }
        if (mostrar_guias) {
            edvista_moldura(j, v, px + D.mi, py + D.mt, D.ancho - D.mi - D.md, D.alto - D.mt - D.mb, 0x6FA8DC);
            for (int i = 0; i < D.ngv; i++) edvista_linha(j, v, px + D.gv[i], py, px + D.gv[i], py + D.alto, 0xD81B9B);
            for (int i = 0; i < D.ngh; i++) edvista_linha(j, v, px, py + D.gh[i], px + D.ancho, py + D.gh[i], 0xD81B9B);
            if (D.sangrado > 0) edvista_moldura(j, v, px - D.sangrado, py - D.sangrado, D.ancho + 2 * D.sangrado, D.alto + 2 * D.sangrado, 0xE57373);
            const pagina_t *p = PG(k);
            for (int i = 0; i < p->n; i++) {                                           /* marco fino de los cuadros de texto */
                const cuadro_t *c = &p->c[i];
                if (c->tipo != Q_TEXTO || c->rot % 360) continue;
                edvista_moldura(j, v, px + c->x, py + c->y, c->l, c->a, c->sel || c->id == ed_id ? 0x2F7FD0 : 0xC8C8C8);
                if (c->his >= 0 && c->his < D.nhis && c->sig == 0 && LAY[c->his].desborda) {              /* indicador de texto que no cabe */
                    int ix, iy;
                    edvista_para_tela(v, px + c->x + c->l, py + c->y + c->a, &ix, &iy);
                    g_retangulo(j, ix - 14, iy - 14, 14, 14, 0xC62828);
                    g_texto(j, ix - 11, iy - 15, "+", 0xFFFFFF);
                }
                if (c->sig) {                                                          /* enlace: pequeña punta de flecha */
                    int ix, iy;
                    edvista_para_tela(v, px + c->x + c->l, py + c->y + c->a, &ix, &iy);
                    g_retangulo(j, ix - 14, iy - 14, 14, 14, 0x2E7D4B);
                    g_texto(j, ix - 11, iy - 15, ">", 0xFFFFFF);
                }
            }
        }
        /* selección y cursor del texto en edición */
        cuadro_t *ce = ed_id ? cuadro_por_id(ed_id, NULL) : NULL;
        int dn = 0;
        if (ce) cuadro_por_id(ed_id, &dn);
        if (ce && dn == k && ce->his >= 0 && ce->his < D.nhis) {
            disp_t *d = &LAY[ce->his];
            int a, b;
            ed_rango(&a, &b);
            for (int i = 0; i < d->n; i++) {                                           /* trozos seleccionados */
                const linea_t *l = &d->l[i];
                int ia = a > l->ini ? a : l->ini, ib = b < l->fin ? b : l->fin;
                if (ib <= ia || l->fid != ce->id) continue;
                long wa = lin_x(d, l, ia), wb = lin_x(d, l, ib);
                int x0, y0, x1, y1;
                punto_de_cuadro(ce, k, l->x + (int)(wa / 1000), l->y - l->asc, &x0, &y0);
                punto_de_cuadro(ce, k, l->x + (int)(wb / 1000), l->y - l->asc + l->h, &x1, &y1);
                int s0x, s0y, s1x, s1y;
                edvista_para_tela(v, x0, y0, &s0x, &s0y); edvista_para_tela(v, x1, y1, &s1x, &s1y);
                for (int yy = s0y; yy < s1y; yy++) for (int xx = s0x; xx < s1x; xx++) rd_pix(&r, xx, yy, 0x802F7FD0, 255);
            }
            int fid, cx, cy, ch;
            if (lay_cursor(d, ed_cur, &fid, &cx, &cy, &ch) && fid == ce->id) {
                int w0x, w0y, w1x, w1y;
                punto_de_cuadro(ce, k, cx, cy, &w0x, &w0y); punto_de_cuadro(ce, k, cx, cy + ch, &w1x, &w1y);
                int s0x, s0y, s1x, s1y;
                edvista_para_tela(v, w0x, w0y, &s0x, &s0y); edvista_para_tela(v, w1x, w1y, &s1x, &s1y);
                px_rect_linea(&r, s0x, s0y, s0x, s1y, 0xFF000000);
            }
        }
    }
    if (herr_arr) {                                                                  /* rectángulo de la herramienta de dibujo */
        int x = herr_x0 < herr_x1 ? herr_x0 : herr_x1, y = herr_y0 < herr_y1 ? herr_y0 : herr_y1;
        edvista_moldura(j, v, x, y, herr_x0 < herr_x1 ? herr_x1 - herr_x0 : herr_x0 - herr_x1, herr_y0 < herr_y1 ? herr_y1 - herr_y0 : herr_y0 - herr_y1, 0x2F7FD0);
    }
    if (guia_arr) {
        int px, py;
        pag_pos(cur, &px, &py);
        if (guia_arr == 1) edvista_linha(j, v, px + guia_val, py - 200, px + guia_val, py + D.alto + 200, 0xD81B9B);
        else edvista_linha(j, v, px - 200, py + guia_val, px + D.ancho + 200, py + guia_val, 0xD81B9B);
    }
}

/* ------------------------------------------------------------ gestos de mover, escalar y girar */
static void gesto_empezar(void)
{
    pagina_t *p = P();
    g_activa = true; g_cambio = false;
    for (int i = 0; i < p->n; i++) { g_x[i] = p->c[i].x; g_y[i] = p->c[i].y; g_l[i] = p->c[i].l; g_a[i] = p->c[i].a; }
}
/* Ajusta dx, dy (mundo) para que los bordes y el centro de lo que se mueve se peguen a guías, márgenes y bordes de la página. */
static void imanes_mover(int *dx, int *dy)
{
    if (!vs.iman) return;
    int tol = CASO_GUIA * 1000 / vs.zoom;
    pagina_t *p = P();
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool hay = false;
    for (int i = 0; i < p->n; i++) {
        if (!p->c[i].sel) continue;
        int a = g_x[i] + *dx, b = g_y[i] + *dy, c = a + g_l[i], d = b + g_a[i];
        if (!hay) { x0 = a; y0 = b; x1 = c; y1 = d; hay = true; continue; }
        if (a < x0) x0 = a;
        if (b < y0) y0 = b;
        if (c > x1) x1 = c;
        if (d > y1) y1 = d;
    }
    if (!hay) return;
    int bx[3] = { x0, (x0 + x1) / 2, x1 }, by[3] = { y0, (y0 + y1) / 2, y1 };
    int mejor_x = 0, dmx = tol + 1, mejor_y = 0, dmy = tol + 1;
    for (int k = 0; k < 3; k++) {
        int sx = snap_a(bx[k], tol, true) - bx[k], sy = snap_a(by[k], tol, false) - by[k];
        if (sx != 0 && (sx < 0 ? -sx : sx) < dmx) { dmx = sx < 0 ? -sx : sx; mejor_x = sx; }
        if (sy != 0 && (sy < 0 ? -sy : sy) < dmy) { dmy = sy < 0 ? -sy : sy; mejor_y = sy; }
    }
    *dx += mejor_x; *dy += mejor_y;
}
/* Al soltar tras mover: si el centro quedó sobre otra página, los cuadros pasan a ella. */
static void pasar_de_pagina(void)
{
    if (en_maestra || D.npag < 2) return;
    int x, y, l, a, r;
    if (!sel_caja(&x, &y, &l, &a, &r)) return;
    int k = pag_en(x + l / 2, y + a / 2);
    if (k < 0 || k == cur) return;
    pagina_t *o = P(), *d = &D.pag[k];
    int ox, oy, dx, dy;
    pag_pos(cur, &ox, &oy); pag_pos(k, &dx, &dy);
    for (int i = o->n - 1; i >= 0; i--) {
        if (!o->c[i].sel) continue;
        cuadro_t *n = pag_nuevo_cuadro(d);
        if (!n) break;
        int id = o->c[i].id;
        *n = o->c[i];
        n->id = id; n->x += ox - dx; n->y += oy - dy;
        for (int q = i; q + 1 < o->n; q++) o->c[q] = o->c[q + 1];
        o->n--;
    }
    cur = k;
    sync_sel();
}

static void cb_aviso(void *ctx, int ev, int a, int b, int c, int d, bool fim)
{
    (void)ctx;
    pagina_t *p = P();
    int px, py;
    pag_pos(cur, &px, &py);
    switch (ev) {
    case EDVISTA_E_CLIQUE: {
        bool mayus = (d & 1) != 0;
        if (enlazando && a >= 0) {
            cuadro_t *dst = cuadro_por_id(a, NULL), *src = cuadro_por_id(enlazando, NULL);
            enlazar_con(src, dst);
            enlazando = 0;
            break;
        }
        ed_terminar(true);
        if (a >= 0) {
            int donde = cur;
            cuadro_t *f = cuadro_por_id(a, &donde);
            if (f) {
                if (!en_maestra && donde >= 0 && donde != cur) { if (!mayus) sel_limpiar(); cur = donde; p = P(); f = cuadro_por_id(a, NULL); }
                if (mayus) { f->sel = !f->sel; if (f->sel && f->grupo) sel_grupo(p, f); }
                else if (!f->sel) { sel_limpiar(); sel_grupo(p, f); }
            }
        } else if (!mayus) sel_limpiar();
        sel_cambio();
        break;
    }
    case EDVISTA_E_RET: {
        if (!fim) break;
        int k = pag_en((a + c) / 2, (b + d) / 2);
        if (k >= 0 && k != cur) { cur = k; p = P(); pag_pos(cur, &px, &py); }
        for (int i = 0; i < p->n; i++) {
            const cuadro_t *f = &p->c[i];
            if (px + f->x >= a && py + f->y >= b && px + f->x + f->l <= c && py + f->y + f->a <= d) sel_grupo(p, &p->c[i]);
        }
        sel_cambio();
        break;
    }
    case EDVISTA_E_MOVER: {
        if (!g_activa) gesto_empezar();
        int dx = a - vs.s0x, dy = b - vs.s0y;
        imanes_mover(&dx, &dy);
        for (int i = 0; i < p->n; i++) if (p->c[i].sel && !p->c[i].bloqueado) { p->c[i].x = g_x[i] + dx; p->c[i].y = g_y[i] + dy; }
        vs.sx = vs.s0x + dx; vs.sy = vs.s0y + dy;
        if (dx || dy) g_cambio = true;
        lay_invalidar();
        if (fim) {
            g_activa = false;
            if (g_cambio) { pasar_de_pagina(); registrar("quati: mover %d %d\n", dx, dy); commit(_("Mover")); }
            cargar_inspetor();
        }
        break;
    }
    case EDVISTA_E_ESCALAR: {
        if (!g_activa) gesto_empezar();
        int ol = vs.s0l > 0 ? vs.s0l : 1, oa = vs.s0a > 0 ? vs.s0a : 1;
        for (int i = 0; i < p->n; i++) {
            if (!p->c[i].sel) continue;
            cuadro_t *f = &p->c[i];
            f->x = a - px + (g_x[i] - (vs.s0x - px)) * c / ol;
            f->y = b - py + (g_y[i] - (vs.s0y - py)) * d / oa;
            f->l = limitar_i(g_l[i] * c / ol, 10, 20000);
            f->a = limitar_i(g_a[i] * d / oa, f->tipo == Q_LINEA ? 0 : 10, 20000);
        }
        g_cambio = true;
        lay_invalidar();
        if (fim) {
            g_activa = false;
            for (int i = 0; i < p->n; i++) if (p->c[i].sel && p->c[i].tipo == Q_WORDART) { /* el WordArt se vuelve a dibujar a su nuevo tamaño */ }
            cargar_inspetor(); commit(_("Cambiar tamaño"));
        }
        break;
    }
    case EDVISTA_E_GIRAR:
        if (n_sel() != 1) { vs.srot = 0; break; }
        sel_primero()->rot = a;
        if (fim) { cargar_inspetor(); commit(_("Girar")); }
        break;
    case EDVISTA_E_ZOOM:
        if (vs.zoom > 8000) edvista_zoom(&vs, 8000, vs.x + vs.l / 2, vs.y + vs.a / 2);
        break;
    default: break;
    }
}

/* ------------------------------------------------------------ reglas y panel de páginas */
static int RUL_X, RUL_Y, RUL_W, RUL_H;       /* esquina y tamaño del conjunto reglas + lienzo */
static void dibujar_reglas(void)
{
    int px, py;
    pag_pos(cur, &px, &py);
    int x0 = vs.x, y0 = vs.y;
    g_retangulo(jn, RUL_X, RUL_Y, RUL_W, RUL, mod_tema.superficie);
    g_retangulo(jn, RUL_X, RUL_Y + RUL, RUL, RUL_H - RUL, mod_tema.superficie);
    g_retangulo(jn, RUL_X, RUL_Y + RUL - 1, RUL_W, 1, mod_tema.borde);
    g_retangulo(jn, RUL_X + RUL - 1, RUL_Y + RUL, 1, RUL_H - RUL, mod_tema.borde);
    /* la página actual, en blanco sobre la regla */
    int sx, sy;
    edvista_para_tela(&vs, px, py, &sx, &sy);
    int pl = D.ancho * vs.zoom / 1000, pa = D.alto * vs.zoom / 1000;
    int a0 = sx < x0 ? x0 : sx, a1 = sx + pl > x0 + vs.l ? x0 + vs.l : sx + pl;
    if (a1 > a0) g_retangulo(jn, a0, RUL_Y, a1 - a0, RUL - 1, 0xFFFFFF);
    int b0 = sy < y0 ? y0 : sy, b1 = sy + pa > y0 + vs.a ? y0 + vs.a : sy + pa;
    if (b1 > b0) g_retangulo(jn, RUL_X, b0, RUL - 1, b1 - b0, 0xFFFFFF);
    /* marcas cada milímetro, cada medio centímetro y cada centímetro, según el zoom */
    static const int pasos[5] = { 10, 50, 100, 500, 1000 };
    int paso = 1000;
    for (int i = 0; i < 5; i++) if (pasos[i] * vs.zoom / 1000 >= 7) { paso = pasos[i]; break; }
    int etiq = 100;
    while (etiq * vs.zoom / 1000 < 34) etiq *= (etiq == 100 ? 5 : 2);
    for (int dx = 0; ; dx += paso) {
        int x = sx + dx * vs.zoom / 1000;
        if (x > x0 + vs.l) break;
        if (x < x0) continue;
        bool cm = dx % 100 == 0;
        g_retangulo(jn, x, RUL_Y + (cm ? RUL - 8 : RUL - 4), 1, cm ? 7 : 3, mod_tema.texto_fraco);
        if (dx % etiq == 0) { char t[12]; formatar_texto(t, sizeof t, "%d", dx / 100); g_texto(jn, x + 2, RUL_Y - 1, t, mod_tema.texto_fraco); }
    }
    for (int dx = -paso; ; dx -= paso) {
        int x = sx + dx * vs.zoom / 1000;
        if (x < x0) break;
        if (x > x0 + vs.l) continue;
        bool cm = dx % 100 == 0;
        g_retangulo(jn, x, RUL_Y + (cm ? RUL - 8 : RUL - 4), 1, cm ? 7 : 3, mod_tema.texto_fraco);
    }
    for (int dy = 0; ; dy += paso) {
        int y = sy + dy * vs.zoom / 1000;
        if (y > y0 + vs.a) break;
        if (y < y0) continue;
        bool cm = dy % 100 == 0;
        g_retangulo(jn, RUL_X + (cm ? RUL - 8 : RUL - 4), y, cm ? 7 : 3, 1, mod_tema.texto_fraco);
    }
    for (int dy = -paso; ; dy -= paso) {
        int y = sy + dy * vs.zoom / 1000;
        if (y < y0) break;
        if (y > y0 + vs.a) continue;
        g_retangulo(jn, RUL_X + (dy % 100 == 0 ? RUL - 8 : RUL - 4), y, dy % 100 == 0 ? 7 : 3, 1, mod_tema.texto_fraco);
    }
    /* posición del puntero */
    if (vs.hover) {
        g_retangulo(jn, vs.sobre_x, RUL_Y + 2, 1, RUL - 4, mod_tema.acento);
        g_retangulo(jn, RUL_X + 2, vs.sobre_y, RUL - 4, 1, mod_tema.acento);
    }
}

static int pan_Y, pan_alto_hoja;     /* y donde empieza la lista de páginas y el alto de una miniatura */
static int MINI_L = PAN_L - 28;
static void pan_geom(void)
{
    MINI_L = PAN_L - 28;
    pan_alto_hoja = (int)((long long)MINI_L * D.alto / D.ancho);
    if (pan_alto_hoja > 160) pan_alto_hoja = 160;
}
static int pan_item_y(int k) { return pan_Y + 4 + k * (pan_alto_hoja + 22) - pan_scroll; }
static void dibujar_panel(void)
{
    int top = MENU_A + TB_A + FM_A;
    g_retangulo(jn, 0, top, PAN_L, jn->alt - EST_A - top, mod_tema.barra);
    g_retangulo(jn, PAN_L - 1, top, 1, jn->alt - EST_A - top, mod_tema.borde);
    pan_Y = top + 62;
    pan_geom();
    rd_t r;
    int n = en_maestra ? D.nmae : D.npag;
    for (int k = 0; k < n; k++) {
        int y = pan_item_y(k);
        if (y + pan_alto_hoja + 18 < pan_Y || y > jn->alt - EST_A) continue;
        int x = (PAN_L - MINI_L) / 2;
        bool actual = k == cur;
        g_retangulo(jn, x - 3, y - 3, MINI_L + 6, pan_alto_hoja + 6, actual ? mod_tema.acento : mod_tema.borde);
        g_retangulo(jn, x, y, MINI_L, pan_alto_hoja, 0xFFFFFF);
        memset(&r, 0, sizeof r);
        r.px = jn->px; r.stride = jn->larg; r.cx0 = x; r.cx1 = x + MINI_L;
        r.cy0 = y < pan_Y ? pan_Y : y; r.cy1 = y + pan_alto_hoja > jn->alt - EST_A ? jn->alt - EST_A : y + pan_alto_hoja;
        r.ox = x; r.oy = y; r.zoom = MINI_L * 1000 / D.ancho;
        sink_t s = rd_sink(&r);
        if (en_maestra) dib_maestra(&s, k); else dib_pagina(&s, k, true);
        char t[40];
        const pagina_t *pg = PG(k);
        formatar_texto(t, sizeof t, "%d %s", k + 1, pg->nombre[0] && !(pg->nombre[0] >= '0' && pg->nombre[0] <= '9') ? pg->nombre : "");
        if (y + pan_alto_hoja + 4 < jn->alt - EST_A - 16) g_texto(jn, x, y + pan_alto_hoja + 4, t, actual ? mod_tema.acento : mod_tema.texto);
    }
}
static int pan_pagina_en(int x, int y)
{
    int n = en_maestra ? D.nmae : D.npag;
    for (int k = 0; k < n; k++) { int yy = pan_item_y(k); if (y >= yy - 3 && y <= yy + pan_alto_hoja + 20 && x < PAN_L) return k; }
    return -1;
}

/* ------------------------------------------------------------ barras y estado */
static void herr_botones(void)
{
    tb[B_SEL].ativo = herr == H_SEL;
    tb[B_TEXTO].ativo = herr == H_TEXTO; tb[B_FORMA].ativo = herr == H_FORMA; tb[B_LINEA].ativo = herr == H_LINEA;
    tb[B_WORDART].ativo = herr == H_WORDART; tb[B_TABLA].ativo = herr == H_TABLA;
    tb[B_DOBLE].ativo = D.doble;
    tb[B_DESH].desabilitado = !ed_desfazer_pode(&pilha);
    tb[B_REH].desabilitado = !ed_refazer_pode(&pilha);
    tb[B_FRENTE].desabilitado = tb[B_ATRAS].desabilitado = n_sel() == 0;
}
static void estado_texto(void)
{
    char t[120];
    formatar_texto(t, sizeof t, "%s %d %%", _("Zoom"), (vs.zoom * 100 + 189) / 378);
    barra_estado_texto(&est, 0, t);
    formatar_texto(t, sizeof t, "%s %d/%d%s", en_maestra ? _("Maestra") : _("Página"), cur + 1, n_vista(), en_maestra ? "" : "");
    barra_estado_texto(&est, 1, t);
    cuadro_t *c = sel_primero();
    if (c && n_sel() == 1) formatar_texto(t, sizeof t, "%d,%d x %d,%d mm", c->x / 10, c->x % 10, c->l / 10, c->l % 10);
    else formatar_texto(t, sizeof t, "%d %s", n_sel(), _("seleccionados"));
    barra_estado_texto(&est, 2, t);
    cuadro_t *ct = sel_primero();
    if (!aviso[0] && ct && ct->tipo == Q_TABLA && tabla_desborda(ct)) dizer(_("La tabla es más alta que su cuadro: agranda el cuadro o quita texto"));
    const char *ayuda = aviso[0] ? aviso : enlazando ? _("Haz clic en el cuadro de texto que continúa este") : herr != H_SEL ? _("Arrastra en la página para dibujar el cuadro") : ed_id ? _("Escribiendo: Esc termina") : _("Doble clic en un cuadro de texto para escribir");
    barra_estado_texto(&est, 3, ayuda);
}
static void layout(void)
{
    int W = jn->larg, H = jn->alt;
    barra_menu_iniciar(&menu, 0, 0, W);
    int bx = 4;
    for (int i = 0; i < B_N; i++) {
        tb[i].y = MENU_A + 3; tb[i].a = 28;
        mbotao_ajustar(&tb[i]);
        if (i == B_DESH || i == B_SEL || i == B_FRENTE || i == B_ZMENOS || i == B_DOBLE) bx += 6;
        tb[i].x = bx;
        bx += tb[i].l + 2;
    }
    int top = MENU_A + TB_A + FM_A;
    combo_fuentes_iniciar(&cfam, 6, MENU_A + TB_A + 4, 150);
    combo_iniciar(&cb_tam, 162, MENU_A + TB_A + 4, 54, SIZES, (int)(sizeof SIZES / sizeof SIZES[0]), true, 7411);
    int fx = 222;
    for (int i = 0; i < FB_N; i++) {
        fb[i].y = MENU_A + TB_A + 2; fb[i].a = 24;
        mbotao_ajustar(&fb[i]);
        if (i == FB_COL || i == FB_IZQ) fx += 6;
        fb[i].x = fx; fx += fb[i].l + 2;
    }
    combo_iniciar(&cb_inter, fx + 8, MENU_A + TB_A + 4, 70, INTERS, 5, true, 7412);
    cb_estilo.x = fx + 86; cb_estilo.y = MENU_A + TB_A + 4;
    est_nombres_cargar();
    cb_estilo.x = fx + 86;
    RUL_X = PAN_L; RUL_Y = top; RUL_W = W - PAN_L - INS_L; RUL_H = H - EST_A - top;
    edvista_mover(&vs, PAN_L + RUL, top + RUL, RUL_W - RUL, RUL_H - RUL);
    inspetor_iniciar(&ins, W - INS_L, top, INS_L, H - EST_A - top, props, ins.n);
    ins.mudou = ins_mudou; ins.col_nome = 116;
    int larg[4] = { 80, 90, 150, 0 };
    barra_estado_iniciar(&est, 0, H - EST_A, W, 4, larg);
}
static mbotao_t pan_b[5];
static const int PAN_ACC[5] = { A_PAG_NUEVA, A_PAG_DUP, A_PAG_BORRAR, A_PAG_SUBIR, A_PAG_BAJAR };
static void pan_botones(void)
{
    static const char *const tx[5] = { N_("Nueva"), N_("Dup."), N_("Borr."), N_("Subir"), N_("Bajar") };
    int top = MENU_A + TB_A + FM_A;
    for (int i = 0; i < 5; i++) {
        pan_b[i].variante = MB_SECUNDARIO; pan_b[i].texto = tx[i]; pan_b[i].fundo = mod_tema.barra;
        pan_b[i].a = 22; mbotao_ajustar(&pan_b[i]);
        pan_b[i].l = i < 3 ? (PAN_L - 12) / 3 : (PAN_L - 10) / 2;
        pan_b[i].x = i < 3 ? 4 + i * (pan_b[i].l + 1) : 4 + (i - 3) * (pan_b[i].l + 2);
        pan_b[i].y = top + (i < 3 ? 4 : 30);
    }
}
static void redibujar(void)
{
    herr_botones();
    estado_texto();
    titulo();
    pan_botones();
    g_retangulo(jn, 0, 0, jn->larg, jn->alt, mod_tema.barra);
    g_retangulo(jn, 0, MENU_A + TB_A - 1, jn->larg, 1, mod_tema.borde);
    barra_menu_desenhar(jn, &menu);
    for (int i = 0; i < B_N; i++) { tb[i].fundo = mod_tema.barra; mbotao_desenhar(jn, &tb[i]); }
    combo_fuentes_desenhar(jn, &cfam);
    combo_desenhar(jn, &cb_tam);
    for (int i = 0; i < FB_N; i++) { fb[i].fundo = mod_tema.barra; mbotao_desenhar(jn, &fb[i]); }
    combo_desenhar(jn, &cb_inter);
    combo_desenhar(jn, &cb_estilo);
    g_retangulo(jn, 0, MENU_A + TB_A + FM_A - 1, jn->larg, 1, mod_tema.borde);
    dibujar_panel();
    for (int i = 0; i < 5; i++) mbotao_desenhar(jn, &pan_b[i]);
    edvista_desenhar(jn, &vs);
    dibujar_reglas();
    inspetor_desenhar(jn, &ins);
    barra_estado_desenhar(jn, &est);
    jan_mostrar(jn);
}
static void redibujar_lienzo(void)
{
    herr_botones();
    estado_texto();
    edvista_desenhar(jn, &vs);
    dibujar_reglas();
    barra_estado_desenhar(jn, &est);
    jan_mostrar_area(jn, PAN_L, MENU_A + TB_A + FM_A, jn->larg - PAN_L - INS_L, jn->alt - EST_A - MENU_A - TB_A - FM_A);
    jan_mostrar_area(jn, 0, jn->alt - EST_A, jn->larg, EST_A);
}

/* ------------------------------------------------------------ acciones */
static void herramienta(int h) { herr = h; ed_terminar(true); enlazando = 0; }
static void accion(int a)
{
    aviso[0] = 0;
    switch (a) {
    case A_NUEVO: nuevo_documento(); break;
    case A_PLANTILLA: plantilla_dialogo(); break;
    case A_ABRIR: abrir_dialogo(); break;
    case A_GUARDAR: ed_terminar(true); guardar(); break;
    case A_GUARDAR_COMO: ed_terminar(true); guardar_como(); break;
    case A_IMAGEN: ed_terminar(true); insertar_imagen(); break;
    case A_GAL_FORMAS: case A_GAL_ICONOS: case A_GAL_CLIPART: ed_terminar(true); insertar_galeria(a); break;
    case A_INCRUSTAR: {                                       /* las imágenes van dentro del .quati o solo por su ruta */
        bool si = false;
        for (int i = 0; i < D.nres; i++) if (D.res[i].ruta[0] && !D.res[i].incrustar) si = true;
        for (int i = 0; i < D.nres; i++) if (D.res[i].ruta[0]) D.res[i].incrustar = si;
        sucio = true;
        dizer(si ? _("Las imágenes se guardarán dentro del documento") : _("Las imágenes se guardarán solo por su ruta"));
        break;
    }
    case A_PDF: exportar_pdf_dialogo(false); break;
    case A_PDF_IMPRENTA: exportar_pdf_dialogo(true); break;
    case A_PNG: exportar_png_dialogo(); break;
    case A_PREFLIGHT: ed_terminar(true); preflight_menu(); break;
    case A_COMBINAR: combinar_dialogo(); break;
    case A_IMPRIMIR: imprimir_dialogo(); break;
    case A_PROPIEDADES: ed_terminar(true); sel_limpiar(); sel_cambio(); break;
    case A_SALIR: if (pregunta_cambios()) salir_pedido = true; break;
    case A_DESHACER: ed_terminar(true); if (!ed_desfazer(&pilha)) dizer(_("No hay nada que deshacer")); break;
    case A_REHACER: ed_terminar(true); if (!ed_refazer(&pilha)) dizer(_("No hay nada que rehacer")); break;
    case A_CORTAR: if (ed_id) { ed_copiar(true); commit(_("Cortar")); } else { copiar_sel(); borrar_sel(); } break;
    case A_COPIAR: if (ed_id) ed_copiar(false); else copiar_sel(); break;
    case A_PEGAR: if (ed_id) { ed_pegar(); commit(_("Pegar")); } else pegar_clip(); break;
    case A_DUPLICAR: duplicar_sel(); break;
    case A_BORRAR: borrar_sel(); break;
    case A_SELTODO: ed_terminar(true); seleccionar_todo(); break;
    case A_I_TEXTO: herramienta(H_TEXTO); break;
    case A_I_FORMA: {
        char t[400] = "";
        for (int i = 0; i < F_N; i++) { junta_texto(t, _(FORMAS[i]), sizeof t); if (i + 1 < F_N) junta_texto(t, "\n", sizeof t); }
        herramienta(H_FORMA);
        menu_contextual(jn->id, tb[B_FORMA].x, tb[B_FORMA].y + tb[B_FORMA].a, t, 8801);
        break;
    }
    case A_I_LINEA: herramienta(H_LINEA); break;
    case A_I_WORDART: herramienta(H_WORDART); break;
    case A_I_TABLA: herramienta(H_TABLA); break;
    case A_I_NUMPAG: if (!en_maestra) dizer(_("El número de página se pone en una página maestra")); else if (ed_id) { ed_insertar("\x01", 1); commit(_("Número de página")); } else dizer(_("Entra en un cuadro de texto de la maestra")); break;
    case A_H_SEL: herramienta(H_SEL); break;
    case A_FRENTE: orden_z(true); break;
    case A_ATRAS: orden_z(false); break;
    case A_AGRUPAR: agrupar(true); break;
    case A_DESAGRUPAR: agrupar(false); break;
    case A_AL_IZQ: case A_AL_CEN: case A_AL_DER: case A_AL_ARR: case A_AL_MED: case A_AL_ABA: alinear(a); break;
    case A_DIS_H: distribuir(true); break;
    case A_DIS_V: distribuir(false); break;
    case A_GIRAR90: girar90(); break;
    case A_ENLAZAR: { cuadro_t *c = sel_primero(); if (c && c->tipo == Q_TEXTO && n_sel() == 1) { enlazando = c->id; ed_terminar(true); } else dizer(_("Elige un cuadro de texto")); break; }
    case A_ROMPER: romper_enlace(sel_primero()); break;
    case A_CONTINUAR: continuar_en_nuevo(sel_primero()); break;
    case A_ZOOM_MAS: zoom_centro(vs.zoom * 5 / 4); break;
    case A_ZOOM_MENOS: zoom_centro(vs.zoom * 4 / 5); break;
    case A_ZOOM_100: zoom_centro(378); break;
    case A_AJ_PAGINA: ajustar_pagina(); break;
    case A_AJ_ANCHO: ajustar_ancho(); break;
    case A_DOBLE: D.doble = !D.doble; commit(_("Dos páginas")); ajustar_pagina(); break;
    case A_GUIAS: mostrar_guias = !mostrar_guias; break;
    case A_REJILLA: mostrar_rejilla = !mostrar_rejilla; if (mostrar_rejilla && vs.grade < 50) vs.grade = 50; break;
    case A_IMAN: vs.iman = !vs.iman; dizer(vs.iman ? _("Ajuste activado") : _("Ajuste desactivado")); break;
    case A_LIMPIAR_GUIAS: D.ngv = D.ngh = 0; commit(_("Quitar guías")); break;
    case A_PAG_NUEVA: ed_terminar(true); pagina_nueva(false); break;
    case A_PAG_DUP: ed_terminar(true); pagina_nueva(true); break;
    case A_PAG_BORRAR: ed_terminar(true); pagina_borrar(); break;
    case A_PAG_SUBIR: pagina_mover(-1); break;
    case A_PAG_BAJAR: pagina_mover(1); break;
    case A_MAE_EDITAR: maestra_editar(true); break;
    case A_MAE_NUEVA: if (!en_maestra) maestra_editar(true); pagina_nueva(false); break;
    case A_MAE_VOLVER: maestra_editar(false); break;
    case A_ACERCA: mensagem("Quati", _("Quati: maquetación al estilo de Publisher, sencilla.\nPáginas con cuadros de texto enlazados, imágenes, formas, WordArt y tablas;\nmaestras, guías, plantillas, combinar correspondencia y PDF de calidad\n(fuentes incrustadas, sangrado y marcas de corte).\nSoftware libre, licencia GPL v3.")); break;
    case A_NEGRITA: { bool hay; estilo_t e = estilo_actual(&hay); fmt_t f = { NULL, 0, 0, 0, -1, -1 }; if (e.est & 1) f.quita = 1; else f.pon = 1; aplicar_fmt(&f); formato_actualizar(); break; }
    case A_CURSIVA: { bool hay; estilo_t e = estilo_actual(&hay); fmt_t f = { NULL, 0, 0, 0, -1, -1 }; if (e.est & 2) f.quita = 2; else f.pon = 2; aplicar_fmt(&f); formato_actualizar(); break; }
    case A_SUBRAYADO: { bool hay; estilo_t e = estilo_actual(&hay); fmt_t f = { NULL, 0, 0, 0, e.sub ? 0 : 1, -1 }; aplicar_fmt(&f); formato_actualizar(); break; }
    case A_COLOR_TEXTO: {
        bool hay;
        estilo_t e = estilo_actual(&hay);
        uint32_t col = 0xFF000000u | e.color;
        if (seletor_cor_dialogo(_("Color del texto"), &col, false)) { fmt_t f = { NULL, 0, 0, 0, -1, (int)(col & 0xFFFFFF) }; aplicar_fmt(&f); formato_actualizar(); }
        break;
    }
    case A_ALIN_IZQ: aplicar_alin(AL_IZQ); break;
    case A_ALIN_CEN: aplicar_alin(AL_CEN); break;
    case A_ALIN_DER: aplicar_alin(AL_DER); break;
    case A_ALIN_JUST: aplicar_alin(AL_JUST); break;
    case A_PDF_COMPROBAR: comprobar_pdf_menu(); break;
    case A_TAB_UNIR: tabla_celdas_q(0); break;
    case A_TAB_SEPARAR: tabla_celdas_q(1); break;
    case A_TAB_FORMATO: tabla_celdas_q(2); break;
    case A_PARRAFO: dialogo_parrafo_quati(); break;
    case A_TABULADORES: dialogo_tabuladores(); break;
    case A_NIVEL_MAS: aplicar_nivel(1); break;
    case A_NIVEL_MENOS: aplicar_nivel(-1); break;
    case A_EST_NUEVO: pestilo_nuevo(); break;
    case A_EST_ACTUALIZAR: pestilo_actualizar(); break;
    case A_EST_BORRAR: pestilo_borrar(); break;
    case A_CEST_NUEVO: cestilo_nuevo(false); break;
    case A_CEST_ACTUALIZAR: cestilo_nuevo(true); break;
    case A_CEST_BORRAR: cestilo_borrar(); break;
    default: if (a >= A_LISTA_0 && a <= A_LISTA_9) aplicar_lista(a - A_LISTA_0); break;
    }
    if (a >= A_ZOOM_MAS && a <= A_AJ_ANCHO) log_vista();
    registrar("quati: accion %d\n", a);
    sync_sel();
    if (a != A_ABRIR && a != A_NUEVO && a != A_PLANTILLA) cargar_inspetor();
    redibujar();
}
static bool tecla_global(const evento_t *e)
{
    unsigned t = e->tecla;
    bool ctrl = (e->modificadores & 2) && !(e->modificadores & 4);
    if (ctrl) {
        switch (t) {
        case 14: accion(A_NUEVO); return true;
        case 15: accion(A_ABRIR); return true;
        case 19: accion(A_GUARDAR); return true;
        case 16: accion(A_IMPRIMIR); return true;
        case 26: accion(A_DESHACER); return true;
        case 25: accion(A_REHACER); return true;
        case 24: accion(A_CORTAR); return true;
        case 3: accion(A_COPIAR); return true;
        case 22: accion(A_PEGAR); return true;
        case 4: accion(A_DUPLICAR); return true;
        case 1: accion(A_SELTODO); return true;
        case 7: accion(A_AGRUPAR); return true;
        case 2: accion(A_NEGRITA); return true;
        case 9: accion(A_CURSIVA); return true;
        case 21: accion(A_SUBRAYADO); return true;
        default: break;
        }
    }
    int paso = vs.iman && vs.grade ? vs.grade : 10;
    pagina_t *p = P();
    if (t == TECLA_DELETE) { accion(A_BORRAR); return true; }
    if (t == TECLA_ESC) { herr = H_SEL; enlazando = 0; sel_limpiar(); sel_cambio(); redibujar(); return true; }
    if (t == 13 && n_sel() == 1) { cuadro_t *c = sel_primero(); if (c->tipo == Q_TEXTO) { ed_empezar(c->id); redibujar(); return true; } }
    int dx = t == TECLA_ESQUERDA ? -paso : t == TECLA_DIREITA ? paso : 0, dy = t == TECLA_CIMA ? -paso : t == TECLA_BAIXO ? paso : 0;
    if ((dx || dy) && n_sel()) {
        for (int i = 0; i < p->n; i++) if (p->c[i].sel) { p->c[i].x += dx; p->c[i].y += dy; }
        sync_sel(); cargar_inspetor(); commit(_("Mover")); redibujar();
        return true;
    }
    if (t == TECLA_PGUP) { ir_pagina(cur - 1); redibujar(); return true; }
    if (t == TECLA_PGDN) { ir_pagina(cur + 1); redibujar(); return true; }
    if (t == '+' || t == '=') { accion(A_ZOOM_MAS); return true; }
    if (t == '-') { accion(A_ZOOM_MENOS); return true; }
    return false;
}

/* ------------------------------------------------------------ ratón en el lienzo */
static bool en_lienzo(int x, int y) { return x >= vs.x && y >= vs.y && x < vs.x + vs.l && y < vs.y + vs.a; }
static void a_local(int ex, int ey, int *k, int *lx, int *ly)           /* píxel de la ventana -> página y dmm locales */
{
    int wx, wy;
    edvista_para_mundo(&vs, ex, ey, &wx, &wy);
    int p = pag_en(wx, wy);
    if (p < 0) p = cur;
    int px, py;
    pag_pos(p, &px, &py);
    *k = p; *lx = wx - px; *ly = wy - py;
}
/* Posición del texto bajo un punto del ratón, para el cuadro que se edita; -1 si no cae en él. */
static int ed_pos_de_raton(int ex, int ey)
{
    cuadro_t *c = ed_id ? cuadro_por_id(ed_id, NULL) : NULL;
    if (!c) return -1;
    int dn = 0;
    cuadro_por_id(ed_id, &dn);
    int wx, wy, px, py;
    edvista_para_mundo(&vs, ex, ey, &wx, &wy);
    pag_pos(dn, &px, &py);
    int mx = wx - px, my = wy - py;
    if (c->rot % 360) {                                      /* cuadro girado: el punto se lleva al plano sin girar (edición en el espacio girado, D537) */
        int cx = c->x + c->l / 2, cy = c->y + c->a / 2, ux = mx - cx, uy = my - cy;
        int sn = qsen(c->rot), co = qsen(c->rot + 90);
        mx = cx + (ux * co + uy * sn) / 1000; my = cy + (-ux * sn + uy * co) / 1000;
    }
    int lx = mx - c->x, ly = my - c->y;
    lay_todo();
    return lay_pos_en(&LAY[c->his], c->id, dmm_tw(lx), dmm_tw(ly));
}
static int guia_cerca(int ex, int ey, int *vertical)
{
    if (!mostrar_guias) return -1;
    int wx, wy;
    edvista_para_mundo(&vs, ex, ey, &wx, &wy);
    int k = pag_en(wx, wy);
    if (k < 0) return -1;
    int px, py, tol = 4 * 1000 / vs.zoom + 1;
    pag_pos(k, &px, &py);
    for (int i = 0; i < D.ngv; i++) if (wx - px >= D.gv[i] - tol && wx - px <= D.gv[i] + tol) { *vertical = 1; return i; }
    for (int i = 0; i < D.ngh; i++) if (wy - py >= D.gh[i] - tol && wy - py <= D.gh[i] + tol) { *vertical = 0; return i; }
    return -1;
}
static void guia_quitar(int vertical, int i)
{
    if (vertical) { for (int k = i; k + 1 < D.ngv; k++) D.gv[k] = D.gv[k + 1]; D.ngv--; }
    else { for (int k = i; k + 1 < D.ngh; k++) D.gh[k] = D.gh[k + 1]; D.ngh--; }
}
/* Arrastre de una guía (nueva, desde una regla, o existente). Devuelve true si el evento fue suyo. */
static bool tratar_guia(const evento_t *e)
{
    int px, py;
    pag_pos(cur, &px, &py);
    if (e->tipo == EV_CLIQUE && (e->botoes & 1) && !guia_arr) {
        int v = 0, i = -1;
        bool regla_h = e->x >= RUL_X + RUL && e->x < RUL_X + RUL_W && e->y >= RUL_Y && e->y < RUL_Y + RUL;     /* regla de arriba: guía horizontal */
        bool regla_v = e->x >= RUL_X && e->x < RUL_X + RUL && e->y >= RUL_Y + RUL && e->y < RUL_Y + RUL_H;
        if (regla_h || regla_v) { guia_arr = regla_h ? 2 : 1; guia_idx = -1; }
        else if (en_lienzo(e->x, e->y) && (i = guia_cerca(e->x, e->y, &v)) >= 0) {
            int wx, wy;
            edvista_para_mundo(&vs, e->x, e->y, &wx, &wy);
            if (cb_acertar(NULL, wx, wy) < 0) { guia_arr = v ? 1 : 2; guia_idx = i; guia_val = v ? D.gv[i] : D.gh[i]; guia_quitar(v, i); }
        }
        if (!guia_arr) return false;
        int wx, wy;
        edvista_para_mundo(&vs, e->x, e->y, &wx, &wy);
        guia_val = guia_arr == 1 ? wx - px : wy - py;
        return true;
    }
    if (!guia_arr) return false;
    if (e->tipo == EV_MOVER) {
        int wx, wy;
        edvista_para_mundo(&vs, e->x, e->y, &wx, &wy);
        guia_val = guia_arr == 1 ? wx - px : wy - py;
        if (vs.iman) guia_val = edvista_iman(&vs, guia_val);
        redibujar_lienzo();
        return true;
    }
    if (e->tipo == EV_SOLTOU) {
        bool dentro = en_lienzo(e->x, e->y);
        if (dentro) {
            if (guia_arr == 1 && D.ngv < MAXGUIA) D.gv[D.ngv++] = guia_val;
            else if (guia_arr == 2 && D.ngh < MAXGUIA) D.gh[D.ngh++] = guia_val;
            commit(_("Guía"));
        } else if (guia_idx >= 0) commit(_("Quitar guía"));
        guia_arr = 0; guia_idx = -1;
        redibujar();
        return true;
    }
    return true;
}

/* Texto de una celda en el diálogo: el salto de línea interno (\v) se escribe como «¶» (Latin-1 0xB6). */
static void celda_a_dialogo(char *o, const char *i, int n, int max)
{
    int k = 0;
    for (int q = 0; q < n && k < max - 1; q++) o[k++] = i[q] == '\v' ? '\xB6' : i[q];
    o[k] = 0;
}
static void editar_celda_tabla(cuadro_t *c, int lx, int ly)
{
    tgeo_t g;
    tabla_geom(c, &g);
    int col = g.nc - 1, fil = g.nf - 1;
    for (int k = 0; k < g.nc; k++) if (dmm_tw(lx - c->x) < g.x[k + 1]) { col = k; break; }
    for (int r = 0; r < g.nf; r++) if (dmm_tw(ly - c->y) < g.y[r + 1]) { fil = r; break; }
    for (int r = fil; r >= 0 && !g.nr[fil][col]; r--) for (int k = col; k >= 0; k--) if (g.nr[r][k] && r + g.nr[r][k] > fil && k + g.ncs[r][k] > col) { fil = r; col = k; goto hallada; }
hallada:;
    char celdas[TXT_TABLA];
    copia_texto(celdas, c->celdas, sizeof celdas);
    /* localiza la celda (fil, col) */
    char *p = celdas;
    int r = 0, k = 0;
    char *ini = p;
    while (*p) {
        if (r == fil && k == col) break;
        if (*p == '\t') { k++; ini = p + 1; }
        else if (*p == '\n') { r++; k = 0; ini = p + 1; }
        p++;
    }
    if (!(r == fil && k == col)) { tabla_reajustar(c); copia_texto(celdas, c->celdas, sizeof celdas); p = ini = celdas; r = k = 0; while (*p && !(r == fil && k == col)) { if (*p == '\t') { k++; ini = p + 1; } else if (*p == '\n') { r++; k = 0; ini = p + 1; } p++; } }
    char *fin = ini;
    while (*fin && *fin != '\t' && *fin != '\n') fin++;
    char cel[120];
    celda_a_dialogo(cel, ini, (int)(fin - ini), sizeof cel);
    if (!pedir_texto(_("Celda de la tabla"), _("Texto de la celda (¶ = salto de línea; el texto se ajusta solo al ancho):"), cel, sizeof cel)) return;
    for (char *z = cel; *z; z++) if (*z == '\xB6') *z = '\v';
    char nuevo[TXT_TABLA * 2];
    int ia = (int)(ini - celdas);
    memcpy(nuevo, celdas, (size_t)ia);
    nuevo[ia] = 0;
    junta_texto(nuevo, cel, sizeof nuevo);
    junta_texto(nuevo, fin, sizeof nuevo);
    copia_texto(c->celdas, nuevo, sizeof c->celdas);
    commit(_("Editar la tabla"));
    if (tabla_desborda(c)) dizer(_("La tabla es más alta que su cuadro: agranda el cuadro o quita texto"));
}
/* Formato de celdas: quita las entradas de ese tipo para (fila, col) y añade la nueva (spec vacía = solo quitar). */
static void tabx_poner(cuadro_t *c, char tipo, int r, int k, const char *spec)
{
    char nuevo[TXT_TABX] = "", cab[24];
    const char *p = c->tabx;
    formatar_texto(cab, sizeof cab, "%c,%d,%d", tipo, r, k);
    int lc = (int)tam_texto(cab);
    while (*p) {
        const char *fin = p;
        while (*fin && *fin != ';') fin++;
        int n = (int)(fin - p);
        bool igual = n >= lc && memcmp(p, cab, (size_t)lc) == 0 && (p[lc] == ',' || p[lc] == 0 || p[lc] == ';');
        if (!igual && n > 0 && tam_texto(nuevo) + (size_t)n + 2 < sizeof nuevo) { if (nuevo[0]) junta_texto(nuevo, ";", sizeof nuevo); size_t l0 = tam_texto(nuevo); memcpy(nuevo + l0, p, (size_t)n); nuevo[l0 + (size_t)n] = 0; }
        p = *fin ? fin + 1 : fin;
    }
    if (spec && spec[0] && tam_texto(nuevo) + tam_texto(spec) + 2 < sizeof nuevo) { if (nuevo[0]) junta_texto(nuevo, ";", sizeof nuevo); junta_texto(nuevo, spec, sizeof nuevo); }
    copia_texto(c->tabx, nuevo, sizeof c->tabx);
}
static cuadro_t *tabla_sel(void)
{
    cuadro_t *c = sel_primero();
    if (!c || c->tipo != Q_TABLA || n_sel() != 1) { dizer(_("Elige una tabla")); return NULL; }
    return c;
}
/* Acciones de tabla con un diálogo de texto: «fila columna [filas columnas]» (empezando en 1). */
static void tabla_celdas_q(int que)
{
    cuadro_t *c = tabla_sel();
    if (!c) return;
    char t[80] = "1 1 1 2";
    const char *preg = que == 0 ? _("Celdas a unir: fila, columna, número de filas y de columnas (desde 1). Ejemplo: 1 1 1 2") :
                       que == 1 ? _("Celda a separar (cualquiera de las unidas): fila y columna. Ejemplo: 1 1") :
                                  _("Fondo y borde de una celda: fila, columna, fondo RRGGBB (- = ninguno) y grosor del borde en décimas de mm con su color RRGGBB. Ejemplo: 2 1 ffd0d0 20 aa0000");
    if (que == 1) copia_texto(t, "1 1", sizeof t); else if (que == 2) copia_texto(t, "2 1 ffd0d0", sizeof t);
    if (!pedir_texto(que == 0 ? _("Unir celdas") : que == 1 ? _("Separar celdas") : _("Formato de celda"), preg, t, sizeof t)) return;
    int v[4] = { 0, 0, 0, 0 }, nv = 0;
    const char *q = t;
    char col[16] = "", col2[16] = "";
    int gr = 0;
    while (*q) {
        while (*q == ' ') q++;
        if (!*q) break;
        if (que == 2 && nv >= 2) {
            int i = 0;
            char *dst = col[0] || nv > 3 ? col2 : col;
            if (nv == 2) dst = col;
            else if (nv == 3) { while (*q >= '0' && *q <= '9') gr = gr * 10 + (*q++ - '0'); nv++; continue; }
            else dst = col2;
            while (*q && *q != ' ' && i < 15) dst[i++] = *q++;
            dst[i] = 0;
            nv++;
            continue;
        }
        int x = 0;
        while (*q >= '0' && *q <= '9') x = x * 10 + (*q++ - '0');
        if (nv < 4) v[nv] = x;
        nv++;
        while (*q && *q != ' ') q++;
    }
    int r = v[0] - 1, k = v[1] - 1;
    if (r < 0 || r >= c->nf || k < 0 || k >= c->nc) { dizer(_("Esa celda no existe")); return; }
    char spec[60];
    if (que == 0) {
        if (v[2] < 1 || v[3] < 1 || r + v[2] > c->nf || k + v[3] > c->nc) { dizer(_("Las celdas no caben en la tabla")); return; }
        tabx_poner(c, 'u', r, k, "");
        formatar_texto(spec, sizeof spec, "u,%d,%d,%d,%d", r, k, v[2], v[3]);
        tabx_poner(c, 'u', r, k, spec);
    } else if (que == 1) {
        tgeo_t g;
        tabla_geom(c, &g);
        for (int a = 0; a < g.nf; a++) for (int b = 0; b < g.nc; b++)
            if ((g.nr[a][b] > 1 || g.ncs[a][b] > 1) && a <= r && r < a + g.nr[a][b] && b <= k && k < b + g.ncs[a][b]) tabx_poner(c, 'u', a, b, "");
    } else {
        if (col[0] && col[0] != '-') { formatar_texto(spec, sizeof spec, "f,%d,%d,%s", r, k, col); tabx_poner(c, 'f', r, k, spec); }
        else tabx_poner(c, 'f', r, k, "");
        if (gr > 0) { formatar_texto(spec, sizeof spec, "b,%d,%d,%d,%s", r, k, gr, col2[0] ? col2 : "000000"); tabx_poner(c, 'b', r, k, spec); }
        else tabx_poner(c, 'b', r, k, "");
    }
    commit(que == 0 ? _("Unir celdas") : que == 1 ? _("Separar celdas") : _("Formato de celda"));
    if (tabla_desborda(c)) dizer(_("La tabla es más alta que su cuadro: agranda el cuadro o quita texto"));
}

/* Doble clic sobre un cuadro: escribir, editar el texto del WordArt o de una celda. */
static bool doble_clic(const evento_t *e)
{
    int k, lx, ly;
    a_local(e->x, e->y, &k, &lx, &ly);
    int wx, wy;
    edvista_para_mundo(&vs, e->x, e->y, &wx, &wy);
    int id = cb_acertar(NULL, wx, wy);
    if (id < 0) return false;
    int donde = cur;
    cuadro_t *c = cuadro_por_id(id, &donde);
    if (!c) return false;
    if (!en_maestra && donde >= 0) cur = donde;
    sel_limpiar(); c->sel = true; sel_cambio();
    if (c->tipo == Q_TEXTO) {
        ed_empezar(id);
        int pos = ed_pos_de_raton(e->x, e->y);
        if (pos >= 0 && ed_id) ed_cur = ed_anc = pos;
        return true;
    }
    if (c->tipo == Q_WORDART) {
        char t[TXT_WA];
        copia_texto(t, c->wtxt, sizeof t);
        if (pedir_texto("WordArt", _("Texto:"), t, sizeof t) && t[0]) { copia_texto(c->wtxt, t, sizeof c->wtxt); wordart_ajustar(c); sync_sel(); commit(_("Editar WordArt")); }
        return true;
    }
    if (c->tipo == Q_TABLA) {
        int pxl, pyl;
        pag_pos(donde >= 0 ? donde : cur, &pxl, &pyl);
        editar_celda_tabla(c, wx - pxl, wy - pyl);
        return true;
    }
    return false;
}

/* El ratón con una herramienta de dibujo armada. */
static bool tratar_herramienta(const evento_t *e)
{
    if (herr == H_SEL || enlazando) return false;
    if (e->tipo == EV_CLIQUE && (e->botoes & 1) && en_lienzo(e->x, e->y)) {
        edvista_para_mundo(&vs, e->x, e->y, &herr_x0, &herr_y0);
        herr_x1 = herr_x0; herr_y1 = herr_y0;
        herr_arr = true;
        return true;
    }
    if (herr_arr && e->tipo == EV_MOVER) {
        edvista_para_mundo(&vs, e->x, e->y, &herr_x1, &herr_y1);
        redibujar_lienzo();
        return true;
    }
    if (herr_arr && e->tipo == EV_SOLTOU) {
        herr_arr = false;
        edvista_para_mundo(&vs, e->x, e->y, &herr_x1, &herr_y1);
        crear_con_herramienta(herr_x0, herr_y0, herr_x1, herr_y1);
        redibujar();
        return true;
    }
    return false;
}

/* ------------------------------------------------------------ principal */
static void menus_construir(void)
{
    const mi_t *tabs[8] = { M_ARCHIVO, M_EDICION, M_INSERTAR, M_FORMATO, M_ORGANIZAR, M_VER, M_PAGINA, M_AYUDA };
    int cnt[8] = { (int)(sizeof M_ARCHIVO / sizeof M_ARCHIVO[0]), (int)(sizeof M_EDICION / sizeof M_EDICION[0]), (int)(sizeof M_INSERTAR / sizeof M_INSERTAR[0]), (int)(sizeof M_FORMATO / sizeof M_FORMATO[0]),
                   (int)(sizeof M_ORGANIZAR / sizeof M_ORGANIZAR[0]), (int)(sizeof M_VER / sizeof M_VER[0]), (int)(sizeof M_PAGINA / sizeof M_PAGINA[0]), 1 };
    for (int m = 0; m < 8; m++) {
        menu_txt[m][0] = 0;
        for (int i = 0; i < cnt[m]; i++) {
            junta_texto(menu_txt[m], tabs[m][i].acc ? _(tabs[m][i].txt) : tabs[m][i].txt, sizeof menu_txt[m]);
            if (i + 1 < cnt[m]) junta_texto(menu_txt[m], "\n", sizeof menu_txt[m]);
            menu_acc[m][i] = tabs[m][i].acc;
        }
        menu.nomes[m] = _(MENU_NOMBRES[m]);
        menu.itens[m] = menu_txt[m];
    }
    menu.n = 8;
}
static void iniciar_botones(void)
{
    static const char *const icono[B_N] = { "documento-novo", "abrir", "guardar", "voltar", "avancar", NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL };
    static const char *const texto[B_N] = { NULL, NULL, NULL, NULL, NULL, N_("Elegir"), N_("Texto"), N_("Imagen"), N_("Forma"), N_("Línea"), "WordArt", N_("Tabla"), N_("Frente"), N_("Atrás"), "-", "+", N_("2 pág."), "PDF" };
    for (int i = 0; i < B_N; i++) {
        memset(&tb[i], 0, sizeof tb[i]);
        tb[i].variante = icono[i] ? MB_ICONO : MB_PLANO;
        tb[i].icone = icono[i];
        tb[i].texto = texto[i];
        tb[i].fundo = mod_tema.barra;
    }
    tb[B_ZMENOS].variante = tb[B_ZMAS].variante = MB_SECUNDARIO;
    tb[B_PDF].variante = MB_PRIMARIO;
    static const char *const ft[FB_N] = { "N", "C", "S", "A", "|<", "|=", ">|", "|||", "*", "1." };
    for (int i = 0; i < FB_N; i++) {
        memset(&fb[i], 0, sizeof fb[i]);
        fb[i].variante = MB_PLANO; fb[i].texto = ft[i]; fb[i].fundo = mod_tema.barra;
    }
}

int principal(int argc, char **argv)
{
    if (argc >= 2 && argv[1][0] == '-' && argv[1][1] == '-') return modo_sin_ventana(argc, argv);

    jn = jan_abrir(_("Quati"), VENT_L, VENT_A);
    if (!jn) return 1;
    jan_estilo(jn, JAN_REDIMENSIONAVEL | JAN_TELA_CHEIA_OK, 760, 500);
    fuentes_doc_instalar();
    wordart_fuentes_instalar();
    if (!doc_nuevo_con(0, false, 150)) return 1;
    est_resolver_todos();
    ed_desfazer_iniciar(&pilha, 60);
    ult = snap_tomar();
    menus_construir();
    iniciar_botones();
    edvista_iniciar(&vs, 0, 0, 100, 100);
    vs.zoom = 300; vs.ox = 40; vs.oy = 40; vs.grade = 50; vs.iman = true; vs.zoom_100 = 378;     /* 378 = tamaño real a 96 ppp */
    vs.desenhar = cb_desenhar; vs.acertar = cb_acertar; vs.aviso = cb_aviso;
    memset(&ins, 0, sizeof ins);
    ins.menu_prop = -1; ins.editando = -1; ins.arrasto = -1; ins.sel = -1;
    combo_fuentes_iniciar(&cfam, 0, 0, 150);
    cargar_inspetor();
    layout();
    cargar_inspetor();
    if (argc >= 2 && abrir_en(argv[1])) { historial_reiniciar(); }
    else if (argc >= 2) { copia_texto(ruta_arch, argv[1], sizeof ruta_arch); dizer(_("Archivo nuevo")); }
    cur = 0;
    ajustar_pagina();
    sel_cambio();
    redibujar();
    registrar("quati: pronto\n");
    registrar("quati: pos lienzo %d %d %d %d\n", vs.x, vs.y, vs.l, vs.a);
    for (int i = 0; i < B_N; i++) registrar("quati: pos boton %d %d %d %d %d\n", i, tb[i].x, tb[i].y, tb[i].l, tb[i].a);
    for (int i = 0; i < FB_N; i++) registrar("quati: pos formato %d %d %d %d %d\n", i, fb[i].x, fb[i].y, fb[i].l, fb[i].a);
    for (int i = 0; i < menu.n; i++) registrar("quati: pos menu %d %d %d\n", i, menu.x_item[i], menu.l_item[i]);
    registrar("quati: pos inspector %d %d %d %d\n", ins.x, ins.y, ins.l, ins.a);
    registrar("quati: pos estilo %d %d %d %d\n", cb_estilo.x, cb_estilo.y, cb_estilo.l, cb_estilo.a);
    for (int i = 0; i < 5; i++) registrar("quati: pos panel %d %d %d %d %d\n", i, pan_b[i].x, pan_b[i].y, pan_b[i].l, pan_b[i].a);

    evento_t e;
    while (!salir_pedido) {
        if (proximo_evento(jn->id, &e, true) != 1) continue;
        if (e.tipo == EV_FECHAR) { if (pregunta_cambios()) break; continue; }
        if (jan_redimensionar(jn, &e)) { layout(); ajustar_pagina(); redibujar(); continue; }
        if (e.tipo == EV_TEMA) { redibujar(); continue; }
        if (e.tipo == EV_CLIQUE || e.tipo == EV_TECLA) aviso[0] = 0;

        /* lista de formas */
        if (e.tipo == EV_MENU && e.tecla == 8801) {
            if (e.x >= 0 && e.x < F_N) { forma_sel = e.x; herr = H_FORMA; } else herr = H_SEL;
            redibujar();
            continue;
        }
        /* menús, combos y botones */
        if (e.tipo == EV_MENU) {
            int m = barra_menu_tratar(jn, &menu, &e);
            if (m >= 0) { int a = menu_acc[m / 100][m % 100]; if (a) accion(a); continue; }
            int r = combo_fuentes_tratar(jn, &cfam, &e);
            if (r == COMBO_SELECIONOU) { fmt_t f = { cfam.texto, 0, 0, 0, -1, -1 }; aplicar_fmt(&f); redibujar(); continue; }
            r = combo_tratar(jn, &cb_tam, &e);
            if (r == COMBO_SELECIONOU || r == COMBO_ENTROU) { int v = texto_para_int(cb_tam.texto); if (v > 0) { fmt_t f = { NULL, limitar_i(v, 1, 500), 0, 0, -1, -1 }; aplicar_fmt(&f); } redibujar(); continue; }
            r = combo_tratar(jn, &cb_inter, &e);
            if (r == COMBO_SELECIONOU || r == COMBO_ENTROU) { aplicar_inter(limitar_i(texto_para_int(cb_inter.texto), 60, 300)); redibujar(); continue; }
            r = combo_tratar(jn, &cb_estilo, &e);
            if (r == COMBO_SELECIONOU) { int ie = pest_buscar(cb_estilo.texto); if (ie >= 0) aplicar_pestilo(ie); redibujar(); continue; }
            r = inspetor_tratar(jn, &ins, &e);
            if (r == INSPETOR_MUDOU) redibujar();
            continue;
        }
        if (e.tipo == EV_CLIQUE && (e.botoes & 1) && e.y < MENU_A) { barra_menu_tratar(jn, &menu, &e); continue; }
        bool hecho = false;
        for (int i = 0; i < B_N && !hecho; i++) {
            if (!mbotao_tratar(jn, &tb[i], &e)) continue;
            if (!tb[i].desabilitado) accion(TB_ACCION[i]);
            hecho = true;
        }
        for (int i = 0; i < FB_N && !hecho; i++) {
            if (!mbotao_tratar(jn, &fb[i], &e)) continue;
            accion(FB_ACCION[i]);
            hecho = true;
        }
        for (int i = 0; i < 5 && !hecho; i++) {
            if (!mbotao_tratar(jn, &pan_b[i], &e)) continue;
            accion(PAN_ACC[i]);
            hecho = true;
        }
        if (hecho) continue;
        if (e.y >= MENU_A + TB_A - 1 && e.y < MENU_A + TB_A + FM_A) {                     /* barra de formato */
            int r = combo_fuentes_tratar(jn, &cfam, &e);
            if (r == COMBO_SELECIONOU) { fmt_t f = { cfam.texto, 0, 0, 0, -1, -1 }; aplicar_fmt(&f); redibujar(); continue; }
            r = combo_tratar(jn, &cb_tam, &e);
            if (r == COMBO_SELECIONOU || r == COMBO_ENTROU) { int v = texto_para_int(cb_tam.texto); if (v > 0) { fmt_t f = { NULL, limitar_i(v, 1, 500), 0, 0, -1, -1 }; aplicar_fmt(&f); } redibujar(); continue; }
            r = combo_tratar(jn, &cb_inter, &e);
            if (r == COMBO_SELECIONOU || r == COMBO_ENTROU) { aplicar_inter(limitar_i(texto_para_int(cb_inter.texto), 60, 300)); redibujar(); continue; }
            r = combo_tratar(jn, &cb_estilo, &e);
            if (r == COMBO_SELECIONOU) { int ie = pest_buscar(cb_estilo.texto); if (ie >= 0) aplicar_pestilo(ie); redibujar(); continue; }
            if (e.tipo == EV_CLIQUE || e.tipo == EV_SOLTOU) continue;
        }

        /* panel de páginas */
        if (e.tipo == EV_CLIQUE && (e.botoes & 1) && e.x < PAN_L && e.y > MENU_A + TB_A + FM_A) {
            int k = pan_pagina_en(e.x, e.y);
            if (k >= 0) { ed_terminar(true); if (en_maestra) { cur = k; sel_limpiar(); } else ir_pagina(k); redibujar(); }
            continue;
        }
        if (e.tipo == EV_RODA && e.x < PAN_L) { pan_scroll = limitar_i(pan_scroll - (int)(int)e.cliques * 40, 0, 40 * 64); redibujar(); continue; }

        /* teclado */
        if (e.tipo == EV_TECLA) {
            if (ins.foco && ins.editando >= 0) { if (inspetor_tratar(jn, &ins, &e) == INSPETOR_MUDOU) redibujar(); continue; }
            if (combo_tratar(jn, &cb_tam, &e) != COMBO_NADA || combo_tratar(jn, &cb_inter, &e) != COMBO_NADA || combo_tratar(jn, &cb_estilo, &e) != COMBO_NADA) { redibujar(); continue; }
            if (ed_id) {
                bool ctrl = (e.modificadores & 2) != 0;
                if (ctrl && (e.tecla == 26 || e.tecla == 25 || e.tecla == 2 || e.tecla == 9 || e.tecla == 21 || e.tecla == 19 || e.tecla == 14 || e.tecla == 15 || e.tecla == 16)) { tecla_global(&e); continue; }
                if (ed_tecla(&e)) { formato_actualizar(); redibujar_lienzo(); }
                continue;
            }
            if (tecla_global(&e)) continue;
            if (ins.foco) { if (inspetor_tratar(jn, &ins, &e) == INSPETOR_MUDOU) redibujar(); }
            continue;
        }

        /* inspector */
        bool en_ins = e.x >= ins.x && e.y >= ins.y && e.y < ins.y + ins.a;
        if ((e.tipo == EV_CLIQUE && en_ins) || e.tipo == EV_RODA || ins.arrasto >= 0 || (e.tipo == EV_CLIQUE && ins.foco)) {
            if (e.tipo == EV_RODA && !en_ins) goto lienzo;
            int r = inspetor_tratar(jn, &ins, &e);
            if (r != INSPETOR_NADA) redibujar();
            if (en_ins || ins.arrasto >= 0) continue;
        }
        if (e.tipo == EV_MOVER && ins.arrasto >= 0) { inspetor_tratar(jn, &ins, &e); continue; }
        if (e.tipo == EV_SOLTOU && en_ins) { if (inspetor_tratar(jn, &ins, &e) != INSPETOR_NADA) redibujar(); continue; }

    lienzo:
        {
            bool en = en_lienzo(e.x, e.y);
            if (e.tipo == EV_CLIQUE && (e.botoes & 1) && en) ins.foco = false;
            /* la rueda desplaza (con Ctrl hace zoom) */
            if (e.tipo == EV_RODA && en && !(e.modificadores & 2)) {
                int n = (int)e.cliques;
                if (e.modificadores & 1) vs.ox += n * 60; else vs.oy += n * 60;
                redibujar();
                continue;
            }
            if (tratar_guia(&e)) continue;
            if (tratar_herramienta(&e)) continue;
            /* el texto que se edita recibe el ratón dentro de su cuadro */
            if (ed_id) {
                if (e.tipo == EV_CLIQUE && (e.botoes & 1) && en) {
                    int pos = ed_pos_de_raton(e.x, e.y);
                    if (pos >= 0) { ed_cur = pos; if (!(e.modificadores & 1)) ed_anc = pos; ed_x_pref = -1; ed_pend = -1; formato_actualizar(); redibujar_lienzo(); continue; }
                    ed_terminar(true);
                    redibujar();
                } else if (e.tipo == EV_MOVER && (e.botoes & 1) && !vs.modo) {
                    int pos = ed_pos_de_raton(e.x, e.y);
                    if (pos >= 0) { ed_cur = pos; redibujar_lienzo(); }
                    continue;
                } else if (e.tipo == EV_SOLTOU) continue;
            }
            if (e.tipo == EV_CLIQUE && (e.botoes & 1) && e.cliques == 2 && en && herr == H_SEL) { if (doble_clic(&e)) { redibujar(); continue; } }
            if (e.tipo == EV_MOVER && !en && vs.modo == 0) continue;
            int antes_zoom = vs.zoom;
            if (edvista_tratar(jn, &vs, &e) == EDVISTA_MUDOU) {
                herr_botones(); estado_texto();
                if (e.tipo != EV_MOVER || vs.modo == 0 || vs.zoom != antes_zoom) { redibujar(); }
                else { dibujar_reglas(); barra_estado_desenhar(jn, &est); jan_mostrar(jn); }
            }
            if (e.tipo == EV_SOLTOU) { herr_botones(); redibujar(); }
        }
    }
    ed_desfazer_liberar(&pilha);
    snap_soltar(ult);
    res_cache_vaciar(); wa_vaciar();
    for (int i = 0; i < MAXHIS; i++) disp_liberar(&LAY[i]);
    doc_vaciar();
    jan_fechar(jn);
    registrar("quati: fechado\n");
    return 0;
}
