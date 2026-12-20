/* ui.h
 *
 * Micropolis para SaguiOS (D660) -- cliente con la SDL 2: estado compartido, utilidades de dibujo y ventanas.
 * El cliente solo habla con el motor por su API publica (include/mp_*.h). El mapa lo compone vista.c (sin SDL) con
 * el arte de arte.c; los iconos salen de iconos.c.
 */

#ifndef MP_UI_H
#define MP_UI_H

#include "mp_sim.h"
#include "mp_sprite.h"
#include "mp_ext.h"
#include "arte.h"
#include "iconos.h"
#include "vista.h"
#include "layout.h"

#include <SDL.h>
#include <SDL_ttf.h>

/* ---- paleta: oscura, con el acento del tema de SaguiOS (sagui_esq.destaque) ---- */
#define C_FONDO   0x0f1318u
#define C_BARRA   0x151a21u
#define C_PANEL   0x191f27u
#define C_CARTA   0x212833u
#define C_HOVER   0x2b3441u
#define C_BORDE   0x2e3845u
#define C_TEXTO   0xe9eef3u
#define C_TENUE   0x8f9bacu
#define C_AVISO   0xf2c14eu
#define C_MALO    0xe85d55u
#define C_AZUL    0x4f97e6u
#define C_ZONA_R  0x4fbf6au
#define C_ZONA_C  0x4f97e6u
#define C_ZONA_I  0xe8b04au
extern Uint32 ui_acento, ui_acento2, ui_sobre_acento;
#define C_ACENTO  ui_acento
#define C_ACENTO2 ui_acento2

#define TOP_H     50
#define LEFT_W    152
#define RIGHT_W   236
#define RIGHT_MIN 64        /* D665: el panel derecho plegado */
#define BOT_H     26
#define MINI_W    216
#define MINI_H    180

/** Capas del minimapa. */
enum { CAPA_CIUDAD, CAPA_RES, CAPA_COM, CAPA_IND, CAPA_ENERGIA, CAPA_TRAFICO,
       CAPA_CONTAM, CAPA_CRIMEN, CAPA_SUELO, CAPA_POBL, CAPA_N };

/** Ventanas modales. */
enum { VEN_NINGUNA, VEN_PRESUPUESTO, VEN_EVALUACION, VEN_AYUDA, VEN_ESCENARIOS, VEN_NUEVA, VEN_ARCHIVO /* D665, Android */, VEN_AJUSTES /* D665 */, VEN_TRANSPORTE /* D665 */, VEN_TURISMO /* D666 */ };

typedef struct Toast {
    char texto[96];
    int x, y;            /**< Tile al que lleva (o -1). */
    Uint32 nace;
    int tipo;            /**< 0 info, 1 aviso, 2 malo. */
} Toast;

typedef struct App {
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *mini, *tex_vista;
    SDL_Texture *ico32[ICO_N], *ico20[ICO_N];
    TTF_Font *f_xs, *f_s, *f_n, *f_b, *f_t, *f_g;
    MpSim *sim;
    int W, H;                /**< Tamaño lógico de la interfaz (pantalla / escala). */
    int fis_w, fis_h;        /**< D674c: tamaño real del lienzo en píxeles. */
    int k4;                  /**< D674c: escala de la interfaz en cuartos (4 = 100 %, 5 = 125 %, 6 = 150 %, 8 = 200 %). */
    int escala_cfg;          /**< D674c: la de los Ajustes: 0 automática, o 100, 125, 150, 200. */
    int completa;            /**< D674c: pantalla completa activa. */
    int completa_cfg;        /**< D674c: la elegida por el jugador (se guarda en los ajustes). */
    int vent_w, vent_h;      /**< D674c: tamaño de la ventana (sin pantalla completa), para volver a él. */

    Vista vista;
    int vw, vh;              /**< Tamaño del búfer de la vista. */
    float cam_x, cam_y;      /**< Centro de la vista, en tiles. */
    float tgt_x, tgt_y;      /**< Destino del desplazamiento suave. */
    int tgt_on;
    int zoom;                /**< 0..ARTE_NZOOM-1 (16, 24, 32, 48 y 64 px por casilla). */
    int tool;
    int capa;
    int ventana;
    int eval_pend;          /* D674b: evaluar la ciudad en cuanto el censo esté completo */

    /* raton */
    int mx, my;
    int click, click_x, click_y, click_btn;   /**< Clic de este fotograma. */
    int bloquea;             /**< Una ventana modal esta abierta: los botones de debajo no responden. */
    int arrastra;            /**< 0 no, 1 pintando con la herramienta, 2/3 desplazando, 4 minimapa, 5 deslizador, 6 la lupa y 7 un edificio por colocar en Android (D665). */
    int drag_ox, drag_oy;    /**< Punto de origen (pantalla) del desplazamiento. */
    float drag_cx, drag_cy;
    int mover;               /**< Distancia recorrida con el boton derecho (para distinguir clic de arrastre). */
    int pinta_x, pinta_y;    /**< Origen del trazo con la herramienta. */
    int raton_dentro;        /**< El raton esta sobre la ventana (para el desplazamiento por los bordes). */
    int boton_izq;           /**< Boton izquierdo pulsado. */
    int llave[8];            /**< Flechas pulsadas. */
    char ayuda[160];         /**< Texto de la barra inferior (pista del boton bajo el raton). */

    /* globo de ayuda (se dibuja al final del fotograma) */
    int tip_on;
    SDL_Rect tip_ancla;
    char tip_titulo[64], tip_l1[96], tip_l2[96];
    Uint32 tip_col;

    int consulta_x, consulta_y;

    Toast toasts[6];
    SDL_Rect toast_r[6];     /**< Zonas de los avisos del fotograma anterior. */
    int n_toasts;

    char ruta[256];          /**< Ultimo fichero de ciudad. */
    char dir_datos[160];     /**< /apps/micropolis */
    char dir_ciudades[160];  /**< Carpeta de partidas del usuario. */
    int pausada_antes;
    Uint32 ultimo_mini;
    int hay_cambios;
    int fps;                 /**< Fotogramas por segundo medidos (barra inferior). */

    /* módulos de ampliación (D664) */
    int subsuelo;
    int moderno;                  /* D664: edificios de servicio con el pixel art del mantenedor (F6) */            /**< Se ve (y se construye) el subsuelo. */
    uint32_t nueva_mods;     /**< Casillas del diálogo de ciudad nueva (MPX_*). */
    int nueva_tam, nueva_terreno; /**< D666: tamaño (TAM_*) y terreno (TERRENO_*) del diálogo de ciudad nueva. */

    /* D665: la ventana de abrir y guardar de Android */
    int archivo_modo;        /**< 0 abrir, 1 guardar. */
    int archivo_tab;         /**< Al abrir: 0 mis ciudades, 1 ejemplos. */
    int archivo_pag;
    char archivo_conf[200];  /**< Lo que espera un segundo toque para confirmarse («s:nombre» sobrescribir, «b:nombre» borrar). */

    /* D665: ajustes de la interfaz (ventana Ajustes; se guardan en dir_conf/ajustes.txt) */
    int linea_sel;           /**< D665: línea elegida en la ventana de transporte (-1 ninguna). */
    int linea_edit;          /**< D665: línea cuyas paradas se eligen en el mapa (-1 si no). */
    int linea_borrar;        /**< D665: el segundo toque de «Borrar la línea». */
    int herr_tam;            /**< Botones de las herramientas: 0 pequeños, 1 normales, 2 grandes. */
    int der_plegado;         /**< El panel de información, plegado en una barra (F7). */
    int mus_on;              /**< D669: música de fondo encendida (Ajustes). */
    int mus_vol;             /**< D669: su volumen, 0..10. */
    int idioma;              /**< D670: 0 el del sistema; 1 + MP_IDIOMA_* el elegido en los Ajustes. */
    int idioma_cli;          /**< D670: 1 + MP_IDIOMA_* si se pidió con --idioma (manda sobre los Ajustes); 0 si no. */
    int sin_musica;          /**< D669: --sin-musica (pruebas): no se abre la tarjeta de sonido. */
    char dir_conf[200];
} App;

/* texto.c: texto, rectángulos redondeados, iconos y botones */
int  ui_fuentes(App *a);
void ui_texto(App *a, TTF_Font *f, const char *t, int x, int y, Uint32 col);
void ui_texto_mayus(App *a, TTF_Font *f, const char *t, int x, int y, Uint32 col);   /* D674b: con Á É Í Ó Ú Ñ Ü */
void ui_texto_c(App *a, TTF_Font *f, const char *t, SDL_Rect r, Uint32 col);   /* centrado */
void ui_texto_d(App *a, TTF_Font *f, const char *t, int xder, int y, Uint32 col); /* alineado a la derecha */
int  ui_ancho(App *a, TTF_Font *f, const char *t);   /* en unidades lógicas */
int  ui_alto_l(const App *a, int h);                  /* D674c: un alto de fuente (píxeles reales) en unidades lógicas */
/* D674c: escala de la interfaz. Con k4 > 4 el renderizador trabaja en coordenadas lógicas; lo que debe verse nítido se
 * dibuja en píxeles reales con el tamaño lógico desactivado (ui_fis_ini / ui_fis_fin). */
typedef struct FisEstado { int hay; SDL_Rect clip; } FisEstado;
int  ui_fis_ini(App *a, FisEstado *e);     /* 1 si hay escala (y hay que llamar a ui_fis_fin) */
void ui_fis_fin(App *a, FisEstado *e);
int  ui_fx(const App *a, int x);           /* coordenada lógica -> píxel real */
int  ui_fy(const App *a, int y);
void ui_raton(const App *a, int *x, int *y);   /* posición del ratón en la ventana -> lógica */
void ui_escala_aplicar(App *a);            /* main.c: recalcula la escala, las fuentes, los iconos y el mapa */
void app_pantalla_completa(App *a, int on);
void mod_soltar_texturas(App *a);          /* modulos.c: los sprites se rehacen al tamaño nuevo */
void ui_rect(App *a, SDL_Rect r, Uint32 col);
void ui_rect_a(App *a, SDL_Rect r, Uint32 col, int alfa);
void ui_marco(App *a, SDL_Rect r, Uint32 col);
void ui_marco_a(App *a, SDL_Rect r, Uint32 col, int alfa);
/** Rectángulo de esquinas redondeadas (suavizadas), con alfa. */
void ui_redondo(App *a, SDL_Rect r, int radio, Uint32 col, int alfa);
/** Rectángulo redondeado con borde de 1 px. */
void ui_redondo_b(App *a, SDL_Rect r, int radio, Uint32 fondo, Uint32 borde);
/** Sombra difusa bajo un rectángulo redondeado. */
void ui_sombra(App *a, SDL_Rect r, int radio, int fuerza);
void ui_circulo(App *a, int cx, int cy, int radio, Uint32 col, int alfa);
/** Icono: lado 32 (herramientas, en color) o 20 (interfaz, teñido con col). */
void ui_icono(App *a, int id, int x, int y, int lado, Uint32 col, int alfa);
int  ui_iconos(App *a);
int  ui_dentro(SDL_Rect r, int x, int y);
int  ui_hover(App *a, SDL_Rect r);
/** ¿Clic izquierdo en r en este fotograma? (lo consume). */
int  ui_clic(App *a, SDL_Rect r);
/** Botón de texto. estilo: 0 normal, 1 principal (acento), 2 sin fondo. */
/* main.c / ventanas.c (D665): abrir y guardar con ruta, y la ventana de ciudades de Android */
int  app_abrir_ruta(App *a, const char *ruta);
int  app_guardar_ruta(App *a, const char *ruta);
void ven_archivo(App *a);
const char *app_dir_ejemplos(void);
/* paneles.c / ventanas.c / main.c (D665): el ancho del panel de herramientas, los ajustes */
int  panel_herramientas_ancho(App *a, int alto);
void ven_ajustes(App *a);
void ven_transporte(App *a);
void ven_turismo(App *a);   /* D666 */
Uint32 mod_color_linea(int c);
void mod_editar_linea(App *a, SDL_Rect vista);   /* D665: el aviso y el botón Hecho al elegir paradas */
int  mod_parada_cerca(App *a, int modo, int tx, int ty, int *px, int *py);
SDL_Rect mod_aviso_rect(App *a, SDL_Rect vista);
void ajustes_cargar(App *a);
/* musica.c (D669): música de fondo */
void musica_iniciar(App *a);
void musica_tic(App *a);
void musica_encender(App *a);
void musica_cerrar(void);
int  musica_piezas(void);
void ajustes_guardar(App *a);
/** D670: pone el idioma de la interfaz (--idioma, el de los Ajustes o el del sistema). */
void idioma_aplicar(const App *a);
int  ui_boton(App *a, SDL_Rect r, const char *t, int estilo, const char *pista);
/** Botón de icono (de interfaz). activo: fondo de acento. */
int  ui_boton_ico(App *a, SDL_Rect r, int ico, int activo, const char *pista);
/** Pide el globo de ayuda junto a ancla. */
void ui_globo(App *a, SDL_Rect ancla, const char *titulo, const char *l1, const char *l2, Uint32 col);
void ui_globo_dibujar(App *a);
void ui_limpiar_cache(App *a);
char *ui_num(char *buf, int n);            /* 12345 -> "12.345" */
Uint32 ui_mezcla(Uint32 a, Uint32 b, int t);
/** Toma el acento del tema de SaguiOS (si se puede) y prepara sus variantes. */
void ui_tema(void);

/* mapa.c */
int  mapa_preparar(App *a, SDL_Rect vista);
void mapa_dibujar(App *a, SDL_Rect vista);
int  mapa_lado(const App *a);
void mapa_origen(const App *a, SDL_Rect v, int *ox, int *oy);
void mapa_a_pantalla(const App *a, SDL_Rect v, int tx, int ty, int *px, int *py);
void mapa_de_pantalla(const App *a, SDL_Rect v, int px, int py, int *tx, int *ty);
void mini_actualizar(App *a);
void mini_dibujar(App *a, SDL_Rect r, SDL_Rect vista);
void mini_clic(App *a, SDL_Rect r, int px, int py);
/** Leyenda de la capa (colores de la rampa y textos de los extremos). */
void mini_leyenda(int capa, Uint32 *c0, Uint32 *c1, Uint32 *c2, const char **bajo, const char **alto);

/** Capas del minimapa: las diez clásicas y las de los módulos de la ciudad. */
int  capas_total(const App *a);
const char *capa_nombre(const App *a, int c);
void mini_leyenda_app(const App *a, Uint32 *c0, Uint32 *c1, Uint32 *c2, const char **bajo, const char **alto);

/* modulos.c: lo que se ve de los módulos de ampliación (D664) */
int  mod_iniciar(App *a, const char *dir_datos);
void mod_dibujar(App *a, SDL_Rect vista);
void mod_mover(App *a, float dt);
void mod_olvidar(void);                  /* al cambiar de ciudad: quita los vehículos */
void mod_demo(App *a, int cx, int cy);   /* construye una muestra de los módulos (--demo-modulos) */
void mod_demo_turismo(App *a);           /* D666: hoteles de muestra (--demo-turismo) */
void mod_demo_educacion(App *a);         /* D674: edificios de la educación y aparcamientos (--demo-educacion) */

/* paneles.c */
void panel_superior(App *a);
void evaluar_ciudad(App *a);       /* D674b: mp_city_evaluation solo con el censo completo */
void panel_herramientas(App *a, SDL_Rect area);
void panel_derecho(App *a, SDL_Rect area, SDL_Rect vista);
void panel_inferior(App *a, SDL_Rect area, SDL_Rect vista);

/* ventanas.c */
void ven_presupuesto(App *a);
void ven_evaluacion(App *a);
void ven_ayuda(App *a);
void ven_escenarios(App *a);
void ven_nueva(App *a);
void ven_toasts(App *a, SDL_Rect area);
void ven_nuevo_aviso(App *a, const MpMsg *m);
void ven_aviso_modulo(App *a, const MpxAviso *av);   /* D669 */

/* main.c */
void app_ir_a(App *a, int tx, int ty);
void app_nueva(App *a, int semilla);
void app_nueva_mods(App *a, int semilla, uint32_t modulos);
/* D666: ciudad nueva con tamaño del mundo (TAM_*) y tipo de terreno (TERRENO_*). */
enum { TAM_PEQUENO = 0, TAM_CLASICO, TAM_GRANDE, TAM_MUY_GRANDE, TAM_ENORME, TAM_N };
enum { TERRENO_ALEATORIO = 0, TERRENO_VACIO, TERRENO_RIO, TERRENO_LAGOS, TERRENO_BOSQUES, TERRENO_ISLA, TERRENO_N };
extern const int k_tamanos[TAM_N][2];
extern const char *const k_tamanos_nombre[TAM_N];
extern const char *const k_terrenos_nombre[TERRENO_N];
extern const char *const k_terrenos_nota[TERRENO_N];
void app_nueva_conf(App *a, int semilla, uint32_t modulos, int tam, int terreno);
void app_escenario(App *a, int n);
void app_guardar(App *a);
void app_abrir(App *a);
void app_velocidad(App *a, int v);
void app_zoom(App *a, SDL_Rect vista, int dz, int en_raton);
#ifdef __ANDROID__
/* android.c (D665): los datos copiados del APK y los gestos de dos dedos (1 si el evento era suyo) */
const char *android_datos(void);
int android_tactil(App *a, const SDL_Event *e, SDL_Rect vista);
#endif

/* strings_es.c */
const char *es_aviso(int num);
const char *es_clase(int c);
const char *es_problema(int p);
const char *es_escenario(int n);
const char *es_herramienta(int tool);
const char *es_herramienta_desc(int tool);
const char *es_capa(int c);

/* herramientas del panel izquierdo */
typedef struct HerrDef {
    int tool;
    int grupo;
    int tecla;
    int icono;
    int lado;       /**< Lado de la zona en casillas (1 si es un tile suelto). */
} HerrDef;
extern const HerrDef herr_tabla[];
extern const int herr_n;
extern const char *const herr_grupos[];
int herr_lado(int tool);
/** D674: ancho y alto en casillas de lo que pone la herramienta (los edificios de la educación no son cuadrados). */
void herr_medida(int tool, int *w, int *h);
/** Herramientas que se ven ahora (las clásicas, las de los módulos de la ciudad o las del subsuelo). */
int herr_lista(const App *a, HerrDef *out, int max);
int herr_coste(int tool);

#endif /* MP_UI_H */
