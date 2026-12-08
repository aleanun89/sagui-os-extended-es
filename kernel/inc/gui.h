// SPDX-License-Identifier: GPL-3.0-only
/* gui.h - área de trabalho e gestor de ventanas (fase 5). */
#ifndef SAGUI_GUI_H
#define SAGUI_GUI_H
#include "tipos.h"
#include "desenho.h"
#include "abi.h"

/* D361: la barra puede ir arriba o abajo y ocultarse sola; BARRA_SUPERIOR son las líneas que la barra
 * reserva arriba hoy (24 de serie, 0 si va abajo o se oculta sola): las ventanas no suben por encima. */
int  barra_topo(void);
int  barra_fundo(void);                             /* las líneas que reserva abajo */
#define BARRA_SUPERIOR barra_topo()

/* Menús montados por el kernel (barra, escritorio): el texto y, para
 * cada línea, la acción que ejecuta la respuesta y el icono. */
#define MENU_NADA (-1)
typedef struct {
    char texto[MENU_MAX_ITENS * (MENU_MAX_TEXTO + 2) + 1];
    int  tam, qtd;
    int  acao[MENU_MAX_ITENS];
    const desenho_t *icone[MENU_MAX_ITENS];
} menu_lista_t;

/* Escritorio (area_trabalho.c) */
bool area_iniciar(void);
void area_fundo(superficie_t *s);          /* copia el fondo listo para el recorte de s */
int  area_icone_em(int x, int y);          /* índice del icono bajo el punto, o -1 */
void area_icone_abrir(int i);
bool area_icone_aceita(int i, int tipo);          /* D590: ¿el icono acepta lo que se arrastra (ARR_TIPO_*)? */
void area_icone_soltar(int i, const char *rutas); /* D590: abre su programa con la primera ruta */
int  area_qtd_icones(void);
void area_icone_retangulo(int i, int *x, int *y, int *l, int *a);
void area_icone_clique(int ic, int x, int y, bool ctrl);   /* botón izquierdo en el escritorio: selección y arrastre (D268) */
bool area_icone_arrasto(int x, int y, uint8_t botoes);     /* movimiento/soltado con un arrastre en marcha; true = consumido */
bool area_icone_tecla(int t, uint32_t mods);               /* flechas, Intro y Esc con el foco en el escritorio */
void area_foco_perder(void);                               /* otra ventana tomó el foco del teclado */
void area_icone_direito(int i, int x, int y);   /* botón derecho en un icono: menú (D051) */
void area_menu_fundo(int x, int y);             /* botón derecho en el escritorio vacío (D051) */
bool area_pendrive(bool presente, const char *rotulo);
int  escrever_atomico(const char *dest, const char *tmp, const void *dados, uint32_t n);   /* /home/.config: escribe y renombra (D268, D290) */
bool area_tela_mudou(void);                /* fondo nuevo después de cambiar el modo de vídeo (D059) */
bool area_fundo_personalizado(void);       /* D112: imagen de fondo elegida en la Configuración */
void area_fundo_padrao(void);
void area_marca_ia(bool ativa);            /* D380: logo «IA Powered» del escritorio */
int  area_fundo_linhas(const uint32_t *px, int y, int n);   /* n líneas de píxeles de ancho de pantalla a partir de la línea y */
void area_idioma_mudou(void);              /* D313: repinta los rótulos de los iconos con el idioma nuevo */
void area_sessao_nova(void);               /* D340: otra sesión: las casillas de los iconos de su carpeta */
void area_fundo_fim(void);                 /* termina la imagen: redibuja el fondo y la pantalla */
void area_abrir_pantalla(void);            /* "Configuración de pantalla" (D066) */
void area_menu_resolucao(menu_lista_t *ml);/* submenú "Resolución" con los modos en caliente (D066) */
bool area_resposta_resolucao(int acao);    /* true si la acción era una resolución (y ya cambió) */

/* Gestor de ventanas (janelas.c) */
bool gui_iniciar(void);                    /* activa el escritorio y el gestor */
bool gui_ativa(void);
uint32_t gui_tc_quadros(void);   /* D245: cuadros de pantalla completa dibujados */
uint32_t gui_tc_fps(void);       /* D245: fps medidos (0 = aún sin medida) */
/* D432: pantalla exclusiva para quien presenta por la GPU (janelas.c; docs/gpu3d.md). */
bool gui_exclusiva_apresentar(int pid, int id, int *ox, int *oy, int *dl, int *da, int *jl, int *ja, bool *nova);
void gui_exclusiva_soltar(int pid, const char *motivo);   /* pid 0: sea de quien sea */
int  gui_exclusiva_estado(uint32_t *vezes);
void gui_redesenhar(int x, int y, int l, int a);
void gui_mostrar(void);
void gui_aviso(const char *texto);   /* notificación en la esquina de la pantalla durante unos segundos */
struct processo;
void janelas_do_processo_fechar(struct processo *p);
int  janelas_contar(int pid);                       /* D043 */
int  janelas_listar(void *v, int n);                /* rellena info_janela_t[] (abi.h) */
void gui_abrir_tarefas(void);                       /* abre el Administrador de tareas o lo trae al frente */

/* Menú contextual (menu.c, D051). Uno solo abierto a la vez, encima de todo.
 * elementos: líneas separadas por '\n'; "-" = separador; "~Texto" = desactivada;
 * "*Texto" = marcada; ">Texto" abre un submenú con las líneas siguientes hasta
 * una línea "<" (D064). La respuesta recibe el índice de la línea (contando
 * todas) o -1 si se canceló, y los dos números pasados en la apertura. */
typedef void (*menu_resposta_t)(int indice, int janela, int dado);
bool menu_abrir(int x, int y, const char *itens, menu_resposta_t resposta, int janela, int dado);
bool menu_abrir_icones(int x, int y, const char *itens, const desenho_t *const *icones, menu_resposta_t resposta,
                       int janela, int dado);   /* icones[linha]: 32x32, dibujados en 16x16 (o NULL) */
void menu_destacar_primeira(void);                  /* abierto con el teclado: la primera línea ya destacada */
bool menu_aberto(void);
int  menu_janela(void);                             /* "janela" del menú abierto (0 = ninguno) */
void menu_cancelar(void);
bool menu_tratar_mouse(int x, int y, unsigned botoes, unsigned mudaram);   /* true = el menú se quedó con el evento */
bool menu_tratar_tecla(int t);
void menu_ancorar_acima(int y);                     /* D361: el próximo menú se abre con su borde de abajo en y (-1 = lo normal) */
void menu_decorar(const char *faixa, int tema);     /* D361: el próximo menú lleva una franja lateral con ese texto (tema 1 = clásico) */
void menu_desenhar(superficie_t *t);
void gui_tela_mudou(void);                          /* D059: recoloca las ventanas en el tamaño nuevo de la pantalla */

void menu_lista_iniciar(menu_lista_t *ml);
void menu_lista_linha(menu_lista_t *ml, const char *linha, int acao, const desenho_t *icone);
int  menu_lista_acao(const menu_lista_t *ml, int indice);
bool menu_lista_abrir(int x, int y, const menu_lista_t *ml, menu_resposta_t resposta, int janela, int dado);

/* Ventanas vistas por la barra de tareas (janelas.c, D065). */
typedef struct {
    int  id, pid;
    bool minimizada, foco;
    char titulo[48];
    char processo[32];
} janela_barra_t;
int  janelas_da_barra(janela_barra_t *v, int max);  /* en orden de creación, sin los diálogos */
void gui_janela_ativar(int id);                     /* trae al frente (y restaura si está minimizada) */
void gui_janela_minimizar(int id);
void gui_janela_menu(int id, int x, int y);         /* el menú de la barra de título, abierto en (x, y) */
bool gui_abrir_unico(const char *processo, const char *caminho, int argc, char *argv[]);
bool gui_tela_cheia_ativa(void);                   /* D422: la ventana con el foco está a pantalla completa */
void gui_sair_tela_cheia(void);                     /* la ventana con el foco sale de la pantalla completa */
int  janelas_por_uso(janela_barra_t *v, int max);   /* orden de uso reciente: visibles desde arriba, luego minimizadas (D119) */
int  gui_janela_focada(void);                       /* id de la ventana con el foco, 0 = ninguna */
void gui_janela_pedir_fechar(int id);               /* el mismo aviso que la X (EV_FECHAR) */

/* Widgets de escritorio (janelas.c, D365). */
void gui_widgets_editar(bool ligar);                /* modo «editar widgets»: se arrastran sin Alt */
bool gui_widgets_editando(void);
int  gui_widgets_contar(void);                      /* ventanas de escritorio abiertas */
void gui_widgets_sessao_nova(void);                 /* termina los widgets de la sesión anterior */

/* Atajos de teclado del gestor de ventanas (atalhos.c, D119). */
bool atalhos_tecla(int t, uint32_t mods);           /* true = el atajo se quedó con la tecla */
bool janela_quer_imprpant(void);                    /* la ventana activa pidió recibir Impr Pant (JAN_IMPRPANT) */
void atalhos_tique(void);                           /* en cada tic: soltar Alt o la tecla Windows */
void atalhos_desenhar(superficie_t *s);             /* panel de Alt+Tab, encima de las ventanas */
bool atalhos_visivel(void);                         /* D195: el panel de Alt+Tab está en la pantalla */
const desenho_t *barra_icone_processo(const char *nome);   /* icono del programa por el nombre del proceso */

/* Barra superior: botón Inicio, botones de las tareas y reloj (barra.c, D065). */
void barra_desenhar(superficie_t *s);
bool barra_tratar_clique(int x, int y, unsigned botoes);  /* clic en la barra (y < BARRA_SUPERIOR) */
void barra_tique(void);                             /* en cada tic: reloj y cambios en las ventanas */
void barra_abrir_inicio(bool teclado);              /* abre (o cierra, si está abierto) el menú Inicio */
void barra_janela_criada(const char *processo);     /* cuenta los programas más usados */
void barra_sessao_nova(void);                       /* D340: otra sesión: sin los programas más usados de la anterior */
/* Bandeja (volumen, red, temperatura) y su panel emergente (barra.c, D114). */
bool barra_popup_mouse(int x, int y, unsigned botoes, unsigned mudaram);   /* true = el panel se quedó con el evento */
bool barra_roda(int x, int y, int dz);              /* rueda sobre el icono o el panel del volumen */
bool barra_popup_tecla(int t);
void barra_popup_desenhar(superficie_t *s);         /* panel (o la sugerencia) encima de todo, debajo del menú */
bool barra_popup_visivel(void);                     /* D195: hay panel o sugerencia de la bandeja */
int32_t barra_info_bandeja(uint32_t ptr, uint32_t n);
/* La barra personalizable (D361). */
int  barra_alt(void);
int  barra_y0(void);                                /* el borde de arriba de la barra en la pantalla */
bool barra_esta_visivel(void);
bool barra_intersecta(int y0, int y1);              /* ¿la franja [y0, y1) toca la barra (si se ve)? */
bool barra_contem(int x, int y);
void barra_tema_mudou(void);                        /* D428: cambió el esquema de apariencia */
void area_tema_mudou(void);                         /* D428: el escritorio se pinta con el esquema nuevo */
void janelas_tema_mudou(void);                      /* D428: EV_TEMA a todas las ventanas y repintado */
void barra_sujar(void);                             /* vuelve a dibujar la barra */
int  barra_cfg(int bc);                             /* un ajuste (BC_*) */
void barra_conf_padrao(void);                       /* los ajustes de serie (al cerrar la sesión) */
int32_t barra_info(uint32_t ptr, uint32_t n);       /* INFO_BARRA */
int32_t barra_gravar(uint32_t ptr, uint32_t n);     /* INFO_BARRA_GRAVAR */
void janelas_area_mudou(void);                      /* el área de trabajo cambió (barra): reajusta las maximizadas */
const char *sessao_utilizador(void);                /* el nombre de la cuenta de la sesión */
void sessao_bloquear(void);                         /* D371: bloquear la pantalla (Windows+L, menú Inicio) */

/* El menú Inicio de columnas (inicio.c, D361, D540): «Dos columnas» y «Moderno». */
#define INICIO_MAX 360
#define IG_FREQ    (-1)   /* los programas más usados (en orden; el panel salta los anclados) */
#define IG_LUGAR   (-2)   /* la columna de la derecha */
#define IG_ENERGIA (-3)   /* el menú del botón de apagado (D540) */
#define IG_AJUSTE  (-4)   /* solo para el buscador: páginas de Configuración (por nombre y palabras clave) */
#define IG_ACCION  (-5)   /* solo para el buscador: apagar, reiniciar, bloquear, captura... */
#define IG_DOC     (-6)   /* documentos recientes; «proc» es el programa que los abre */
#define IG_CUENTA  (-7)   /* el menú del botón de la cuenta */
/* Acciones que el panel pide a barra.c además de las del propio elemento: «INICIO_ACC_x + índice de programa». */
#define INICIO_ACC_ATAJO   2000   /* crear un acceso directo en el escritorio */
#define INICIO_ACC_CARPETA 2500   /* abrir la carpeta del programa en Archivos */
#define INICIO_ACC_QUITAR  3000   /* quitar su acceso directo del escritorio */
#define IDATOS_CLAVE 24
#define IDATOS_RUTA  120
typedef struct {
    char texto[48]; int acao; const desenho_t *icone; int grupo;
    int icono;            /* de los botones de energía y cuenta (1 apagar, 2 reiniciar, 3 cerrar sesión, 4 suspender, 5 cambiar, 6 bloquear) */
    char proc[IDATOS_CLAVE];   /* clave del programa (anclar, recientes); vacía si no se puede anclar */
    char claves[56];      /* palabras clave del buscador (páginas de Configuración, acciones) */
    char ruta[IDATOS_RUTA];    /* IG_DOC: el documento */
} inicio_item_t;   /* grupo >= 0: el de programas */
typedef struct {
    const inicio_item_t *itens; int n;
    char grupos[10][32]; int ngrupos;
    const char *usuario;
    void (*acao)(int a);       /* acción elegida (>= 0) o -1 al cerrarse */
    int x, y_barra, alt_barra; bool acima;
    bool buscador_abajo, translucido, teclado;
    int estilo;                /* BC_MENU_DOS_COL o BC_MENU_MODERNO */
    int nusados;               /* cuántos «más usados» (0-8) */
    bool iconos_grandes, animar, todos_alfa, recientes;
} inicio_pedido_t;
/* Lo que el menú recuerda de la cuenta (inicio_datos.c) */
void idatos_cargar(void);
void idatos_recargar_recientes(void);
void idatos_guardar(void);
int  idatos_nfijados(void);
const char *idatos_fijado(int i);
bool idatos_es_fijado(const char *proc);
bool idatos_fijar(const char *proc, bool si);
int  idatos_uso(const char *proc);
void idatos_usar(const char *proc);
int  idatos_recientes(const char *app, int max, const char **rutas);
const char *idatos_app_de_reciente(const char *ruta);
int  idatos_natajos(void);
const char *idatos_atajo(int i);                    /* «nombre|ruta» */
bool idatos_atajo_poner(const char *nombre, const char *ruta, bool si);
bool area_atajo_crear(const char *nome, const char *caminho, const char *processo, const desenho_t *ic);   /* acceso directo en el escritorio (D540) */
bool area_atajo_quitar(const char *caminho);
bool area_atajo_existe(const char *caminho);
void area_atajos_sincronizar(void);
const desenho_t *barra_icono_de_programa(const char *caminho);
bool barra_programa_tem_atajo(int i);               /* el programa i de la tabla ya tiene acceso directo en el escritorio */
void inicio_painel_tique(void);                     /* la animación de apertura */
bool inicio_painel_abrir(const inicio_pedido_t *p);
bool inicio_painel_aberto(void);
void inicio_painel_fechar(void);                    /* cierra y avisa con -1 */
bool inicio_painel_mouse(int x, int y, unsigned botoes, unsigned mudaram);
bool inicio_painel_roda(int dz);
bool inicio_painel_tecla(int t);
void inicio_painel_desenhar(superficie_t *s);
void inicio_painel_retangulo(int *x, int *y, int *l, int *a);

#endif
