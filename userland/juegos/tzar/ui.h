/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui.h - interfaz original de Tzar: fuentes .FNT, barra y HUD de la partida, selección, órdenes, colocación
 * de edificios y menús principales (D417, fase 4 de docs/tzar.md).
 *
 * Traducción a C de la interfaz de ReTzar (https://github.com/ColCarlo/ReTzar, GPL-3.0-or-later): font.rs,
 * hud.rs (geometría LAYOUT800L, vista de selección, rejilla de órdenes), menu.rs (pantallas y rectángulos) y
 * frontend/gameplay.rs (selección y órdenes). Cada .c dice de qué parte sale.
 *
 * Solo habla con el mundo por las funciones de mundo.h (consultas, comandos y eventos con cursor propio): no
 * escribe nunca en TzMundo. No usa la SDL: dibuja en un lienzo ARGB (TzTela) y recibe la entrada como
 * TzUiEntrada, para probarla sin pantalla; el visor o el programa del juego traduce la SDL.
 */
#ifndef TZAR_UI_H
#define TZAR_UI_H

#include "tzar.h"
#include "mundo.h"
#include "opcoes.h"

/* ------------------------------------------------------------------ lienzo (ui_lienzo.c) */
typedef struct { int w, h; uint32_t *px; } TzTela;          /* 0xAARRGGBB, un píxel por entrada (sin pitch) */
typedef struct { int x, y, w, h; } TzRect;

int tz_tela_criar(TzTela *t, int w, int h);
void tz_tela_liberar(TzTela *t);
int tz_rect_dentro(TzRect r, int x, int y);
/* relleno con alfa (0xAARRGGBB; alfa 255 opaco) */
void tz_tela_preencher(TzTela *t, TzRect r, uint32_t argb);
void tz_tela_moldura(TzTela *t, TzRect r, uint32_t argb);
/* copia el recorte (sx, sy, sw, sh) de la imagen a (dx, dy): alfa 0 nada, 0x80 sombra, el resto opaco; escurecer
 * 0-100 % la oscurece (botones sin disponer) */
void tz_tela_imagem(TzTela *t, const TzImg *im, TzRect src, int dx, int dy, int escurecer);
/* igual pero escalada (vecino más próximo) al rectángulo destino */
void tz_tela_imagem_escala(TzTela *t, const TzImg *im, TzRect src, TzRect dst);
int tz_tela_gravar_bmp(const TzTela *t, const char *ruta);

/* ------------------------------------------------------------------ fuentes .FNT (ui_fonte.c)
 * Una sola lectura de .FNT para todo Tzar: la de dibujo.c (TzFonte de tzar.h, de font.rs). La interfaz dibuja el
 * texto en su lienzo TzTela (con alfa) con sus propias funciones. */
typedef TzFonte TzUiFonte;
#define tz_ui_fonte_ler tz_fonte_ler
#define tz_ui_fonte_liberar tz_fonte_liberar
int tz_ui_fonte_medir(const TzUiFonte *f, const char *txt);                       /* ancho en píxeles (0 sin fuente) */
/* texto Latin-1 (los bytes de los datos) en (x, y) */
void tz_ui_fonte_texto(TzTela *t, const TzUiFonte *f, int x, int y, const char *txt, uint32_t rgb);
/* texto centrado (o a la izquierda) en un rectángulo, recortado con «...» si no cabe */
void tz_ui_fonte_caixa(TzTela *t, const TzUiFonte *f, TzRect r, const char *txt, uint32_t rgb, int centrado);
/* parte el texto en líneas de ancho máximo; escribe hasta max y devuelve cuántas (cada una en 'linha') */
int tz_ui_fonte_quebrar(const TzUiFonte *f, const char *txt, int largura, char linha[][160], int max);

/* ------------------------------------------------------------------ recursos de la interfaz (ui_skin.c) */
#define TZ_UI_CACHE 96
typedef struct {
	TzRecursos *rec;
	TzIni textos;                /* LOCAL/STRINGS, 2 y 3 fundidos */
	TzIni icones;                /* DATA/ICONS.INI */
	TzUiFonte f10, f12b, f14b, f22, fpeq;
	uint32_t cores[8];           /* color de cada reino (COLOR BARS) */
	uint32_t cores_mini[8];
	struct { char chave[96]; int slot; TzImg img; int ok; } cache[TZ_UI_CACHE]; int ncache;
	int ok;
} TzUiSkin;

int tz_ui_skin_carregar(TzUiSkin *s, TzRecursos *r);
/* skin sin datos (pruebas sintéticas y arranque sin juego): fuentes y textos mínimos propios, sin arte */
int tz_ui_skin_vazia(TzUiSkin *s);
void tz_ui_skin_liberar(TzUiSkin *s);
/* IMAGES/<caminho>.BMP (verde transparente, slot = color del reino o -1), en caché; NULL si falta */
const TzImg *tz_ui_img(TzUiSkin *s, const char *caminho, int slot);
/* texto de STRINGS: [secao] chave; si falta, el valor de respaldo (nunca NULL) */
const char *tz_ui_txt(const TzUiSkin *s, const char *secao, const char *chave, const char *respaldo);
/* icono de ICONS.INI (clave) -> imagen y recorte cuadrado; 0 si no está */
int tz_ui_icone(TzUiSkin *s, const char *chave, int slot, const TzImg **img, TzRect *src);
/* icono de la clase de objeto (DATA/OBJECTS/<clase>.INI, «icon» de la civilización) */
int tz_ui_icone_classe(TzUiSkin *s, const TzBiblioteca *b, int classe, int civ, int slot, const TzImg **img, TzRect *src);

/* ------------------------------------------------------------------ entrada (ui_selecao.c) */
enum { TZ_IN_MOVER = 1, TZ_IN_BAIXO, TZ_IN_CIMA, TZ_IN_TECLA, TZ_IN_RODA };
enum { TZ_MOD_SHIFT = 1, TZ_MOD_CTRL = 2, TZ_MOD_ALT = 4, TZ_MOD_BOTAO = 0x100 /* botón izquierdo pulsado (lo pone la interfaz) */ };
enum {   /* teclas que no son un carácter */
	TZ_TC_ESC = 256, TZ_TC_ENTER, TZ_TC_BORRAR, TZ_TC_ESQ, TZ_TC_DIR, TZ_TC_CIMA, TZ_TC_BAIXO, TZ_TC_INICIO, TZ_TC_PGUP,
	TZ_TC_PGDN, TZ_TC_F1 = 300,
};
typedef struct {
	int tipo;                    /* TZ_IN_* */
	int x, y;                    /* píxeles de la ventana */
	int botao;                   /* 1 izquierdo, 2 medio, 3 derecho */
	int tecla;                   /* carácter en minúsculas o TZ_TC_* */
	int mods;                    /* TZ_MOD_* */
	int delta;                   /* rueda */
} TzUiEntrada;

#define TZ_SEL_MAX 128
typedef struct {
	TzId id[TZ_SEL_MAX]; int n;
	TzId grupo[10][TZ_SEL_MAX]; int ngrupo[10];
	uint32_t clique_ms; TzId clique_obj; int clique_classe;
	uint32_t grupo_ms; int grupo_ult;
	int mods;                    /* TZ_MOD_* del clic (Ctrl y Alt cambian lo que elige el doble clic) */
} TzUiSel;

/* ------------------------------------------------------------------ partida (ui_jogo.c, ui_hud.c, ui_selecao.c) */
enum { TZ_UI_NORMAL = 0, TZ_UI_COLOCAR, TZ_UI_ALVO };
#define TZ_UI_BOTOES 8                   /* rejilla de órdenes: 2 x 4 por página */
#define TZ_UI_PILHA 4
#define TZ_UI_JW 64                      /* botones de ventana anotados por pasada */
enum { TZ_PICK_NADA = 0, TZ_PICK_MERCADO0, TZ_PICK_MERCADO1, TZ_PICK_CRUZADA };

typedef struct {
	const TzOrdemDef *def;               /* la orden */
	char hotkey;
	char rotulo[64];                     /* «Construir cuartel» */
	char custo[96];                      /* «oro 50 madera 20» o vacío */
	char motivo[128];                    /* por qué no se puede (vacío si se puede) */
	int ok;                              /* 1 = disponible */
	int classe;                          /* clase que construye o entrena, -1 */
	int tec;                             /* tecnología, -1 */
	char submenu[32];
} TzUiBotao;

typedef struct {
	/* lo que usa (no es suyo) */
	TzUiSkin *skin;
	TzMundo *m;
	const TzBiblioteca *bib;             /* iconos de las clases; puede ser NULL */
	/* vista */
	int w, h;
	TzRect mapa_rect, minimapa_rect, selecao_rect;   /* ventana del mapa, minimapa, vista de selección */
	int camx, camy;                      /* esquina de arriba a la izquierda del mundo, en píxeles */
	TzImg fundo;                         /* el marco de piedra a tamaño de ventana */
	uint32_t *minimapa;                  /* lado*lado del terreno (puede ser NULL; es del llamador) */
	/* entrada */
	TzUiSel sel;
	int modo;                            /* TZ_UI_* */
	int classe_colocar, colocar_cx, colocar_cy, colocar_ok;
	int ordem_idx;                       /* orden pendiente de objetivo (índice en lista) */
	char acao_alvo[48]; int tipo_alvo;
	int mx, my, mods;
	int arrasta, ax, ay;                 /* recuadro de selección */
	int arrasta_mini;
	int pagina;
	char pilha[TZ_UI_PILHA][32]; int npilha;   /* submenús abiertos */
	TzUiBotao botoes[TZ_UI_BOTOES]; int nbotoes, ntotal_botoes;
	TzUiBotao *lista; int nlista, caplista;
	int botao_sobre;                     /* botón bajo el ratón o -1 */
	TzId sel_menu_obj;                   /* objeto cuyo menú se calculó */
	/* avisos y eventos */
	uint32_t ev_cursor;
	char aviso[160]; uint32_t aviso_ate;
	uint32_t agora_ms;
	int botao_press;                     /* botón de órdenes pulsado (se actúa al soltar) */
	int scroll_bordes;                   /* 1 = el ratón en el borde de la ventana mueve la cámara */
	uint32_t ultimo_ms;
	int pedir_menu, pedir_sair;          /* el jugador pidió el menú de partida / salir */
	int pedir_ajuda;                     /* D667: el botón «?» pide la ayuda */
	int trucos_on;                       /* D667: el panel de trucos está permitido (opción «trucos» de tzar.cfg o TZAR_TRUCOS=1) */
	/* ventanas de la partida (ui_janelas.c): 0 ninguna, TZ_UJ_DIPLOMACIA o TZ_UJ_CHAT */
	int janela;
	char chat[72]; int chat_dest;        /* la línea que se escribe y a quién va (0 todos, 1 aliados, 2 enemigos) */
	char chat_hist[6][128]; uint32_t chat_cor[6]; int nchat;   /* las últimas líneas */
	uint32_t chat_ate;                   /* las líneas se ven sobre el mapa hasta entonces (ms) */
	char chat_saida[80];                 /* lo que se mandó: el programa lo lee (IA) y lo vacía */
	int pausa;
	/* ventanas de negocio (ui_negocio.c, v8.5.6): lo que la ventana abierta recuerda y sus botones de la última pasada */
	struct TzJan {
		TzId obj;                         /* taberna, catedral, fábrica, mercado o unidad que manda */
		int aba, rec[2], quant, prop, cat, item, mkt[2], dar_idx;
		int dado_quant, dado_valor, dado_cara, dado_rec; uint32_t dado_ms;   /* dados: la puesta, el resultado y cuándo acaban de rodar */
		int tributo_quant, fab_ouro, fab_item;
		char msg[100]; uint32_t msg_ate;
	} jan;
	struct { TzRect r; int id; } jw[TZ_UI_JW]; int njw;
	int pick, janela_pick;               /* TZ_PICK_*: se espera un clic en el mapa para la ventana (que se reabre luego) */
	struct { int on, px, py, bandeira; uint32_t ms; } fb;   /* última orden con punto en el mapa: la cruz y la bandera animadas */
	TzId pergaminho_pedido;              /* v8.5.6: pergamino cuya historia hay que abrir (el programa del juego lo atiende y pone -1) */
	int pergaminho_ao_chegar;
	int direita;                         /* el panel a la derecha (LAYOUT800R); se cambia con tz_ui_lado */
	/* v8.5.8: el «ojito» (hud.rs holder, contents_owner) y las listas de la rejilla. conteudo_dono = quien lleva los objetos que se ven
	 * en la rejilla en lugar de las órdenes (TZ_NENHUM = cerrado); cel[] = lo que muestra la página actual (objetos, héroes) y
	 * cel_lista cuál de las listas es (TZ_CEL_*). item_alvo = el objeto de una orden «usar» o «soltar» que espera un clic. */
	TzId conteudo_dono;
	TzId cel[TZ_UI_BOTOES]; int ncel, cel_lista;
	TzId item_alvo, item_dono;
	TzId item_padrao;                    /* el objeto por defecto (Alt+clic en la rejilla; Retroceso lo usa) */
	int mods_ev;                         /* las teclas modificadoras del último evento de entrada (TZ_MOD_*) */
	TzId idle_ult;                       /* «campesino parado»: el último elegido */
	/* v8.5.8: los objetivos de la misión (view_quests). El programa del juego los da desde el guion: i = -1 devuelve cuántos; si no,
	 * el texto y el retrato (o NULL) del objetivo i. Sin función, el botón del menú del reino queda apagado. */
	int (*missoes_fn)(void *dados, int i, const char **texto, const char **retrato);
	void *missoes_dados;
	const TzImg *(*retrato_heroi_fn)(void *dados, const TzObj *o);   /* D667: el retrato 48x48 del héroe (.objext) que sale en la vista de selección, o NULL */
	const TzImg *(*retrato_fn)(void *dados, const char *caminho);   /* el retrato (USER\G...bmp del mapa) de un objetivo, o NULL */
	/* estadística para la prueba */
	uint32_t n_comandos;
} TzUi;

int tz_ui_iniciar(TzUi *u, TzUiSkin *s, TzMundo *m, const TzBiblioteca *bib, int w, int h);
void tz_ui_liberar(TzUi *u);
void tz_ui_redimensionar(TzUi *u, int w, int h);
void tz_ui_lado(TzUi *u, int direita);                               /* panel a la izquierda (0) o a la derecha (1) */
/* rectángulos del marco según el lado del panel (hud.rs Layout) */
enum { TZ_UR_MENU = 0, TZ_UR_DIPLOMACIA, TZ_UR_CHAT, TZ_UR_PAINEL, TZ_UR_RELOGIO, TZ_UR_SETA0, TZ_UR_RECURSO0 = TZ_UR_SETA0 + 3,
       TZ_UR_PAUSA = TZ_UR_RECURSO0 + 5, TZ_UR_AJUDA /* D667: botones de pausa y ayuda de la barra de arriba */ };
TzRect tz_ui_rect(const TzUi *u, int qual);
void tz_ui_mover_camara(TzUi *u, int dx, int dy);                    /* en píxeles, con límites */
void tz_ui_centrar(TzUi *u, int cx, int cy);                         /* cámara sobre una casilla */
void tz_ui_entrada(TzUi *u, const TzUiEntrada *e, uint32_t ms);
void tz_ui_tic(TzUi *u, uint32_t ms);                                /* cada cuadro: avisos, selección viva */
/* dibujo: primero el mundo (el llamador), luego esto: marcas de selección sobre el mapa y el marco con el HUD */
void tz_ui_desenhar_marcas(TzUi *u, TzTela *t);
void tz_ui_desenhar_hud(TzUi *u, TzTela *t);

/* selección (ui_selecao.c) */
void tz_ui_sel_limpar(TzUiSel *s);
void tz_ui_sel_vivos(const TzMundo *m, TzUiSel *s);                  /* quita los muertos */
int tz_ui_sel_clique(TzMundo *m, TzUiSel *s, int jogador, int px, int py, int somar, uint32_t ms, TzRect vista);
int tz_ui_sel_caixa(TzMundo *m, TzUiSel *s, int jogador, int x0, int y0, int x1, int y1, int somar);
void tz_ui_sel_grupo_guardar(TzUiSel *s, int g);
int tz_ui_sel_grupo_chamar(TzMundo *m, TzUiSel *s, int g, uint32_t ms, int *duplo);
TzId tz_ui_pick(const TzMundo *m, int px, int py);                   /* objeto bajo un punto del mundo (píxeles) */
/* órdenes: manda los comandos de la orden de clic derecho; devuelve cuántos mandó */
int tz_ui_ordem_direita(TzUi *u, int px, int py, int enfileirar);
int tz_ui_ordem_alvo(TzUi *u, int px, int py, int enfileirar);       /* orden pendiente con objetivo */

/* rejilla de objetos y listas (ui_hud.c, v8.5.8) */
enum { TZ_CEL_NADA = 0, TZ_CEL_CONTEUDO, TZ_CEL_HEROIS, TZ_CEL_ITENS, TZ_CEL_ESPIOES };
int tz_ui_holder_ativo(const TzUi *u);                               /* el botón del ojito: el primero elegido lleva objetos */
void tz_ui_proximo_parado(TzUi *u);                                  /* elige el siguiente campesino parado (tecla N) y centra la vista */
void tz_ui_usar_padrao(TzUi *u, int mods);                           /* Retroceso: usa el objeto por defecto */
void tz_ui_holder_alternar(TzUi *u);                                 /* abre o cierra los objetos que lleva en la rejilla */
void tz_ui_cel_clique(TzUi *u, int i, int direito, int mods);        /* clic en la casilla i de la rejilla de objetos o de una lista */
int tz_ui_icone_objeto(TzUi *u, const TzObj *o, const TzImg **img, TzRect *src);   /* icono de un objeto recogible o de una unidad */
void tz_ui_item_texto(const TzUi *u, const TzObj *o, char *name, size_t nn, char *det, size_t nd);   /* ui_negocio.c */

/* menú de órdenes del objeto seleccionado (ui_hud.c) */
void tz_ui_menu_atualizar(TzUi *u);
void tz_ui_botao_premir(TzUi *u, int i, int mods);
int tz_ui_botao_em(const TzUi *u, int x, int y);
const char *tz_ui_dica(TzUi *u, char *buf, int n);                   /* texto de la línea de ayuda */
void tz_ui_aviso(TzUi *u, const char *fmt, ...);

/* mundo visible (ui_mapa.c): terreno, escena estática y niebla; para el visor y las pruebas */
typedef struct {
	TzTerreno *ter; const TzMapa *mapa; TzEscena *esc;
	uint64_t ms;                         /* reloj del juego (animaciones; el agua cambia cada 250 ms) */
} TzUiMapa;
void tz_ui_mapa_desenhar(TzUi *u, TzTela *t, const TzUiMapa *mp);

/* diplomacia y chat (ui_janelas.c) */
enum { TZ_UJ_DIPLOMACIA = 1, TZ_UJ_CHAT = 2,
       /* v8.5.6 (ui_negocio.c) */
       TZ_UJ_TABERNA, TZ_UJ_DADOS, TZ_UJ_PRESTAMOS, TZ_UJ_INTERCAMBIO, TZ_UJ_COMERCIO, TZ_UJ_OBJETOS, TZ_UJ_CRUZADA, TZ_UJ_TRIBUTO,
       TZ_UJ_RENDICION, TZ_UJ_FABRICA, TZ_UJ_MERCADO,
       /* v8.5.8 */
       TZ_UJ_TRUCOS /* D667: panel de trucos (cheat_panel.rs) */, TZ_UJ_MISSOES /* «Misión actual»: los objetivos del guion (view_quests) */ };
/* identificadores de botón de las ventanas de negocio (u->jw[].id) */
enum {
	TZ_W_FECHAR = 1, TZ_W_ABA0 = 10 /* 10..16: pestañas de la taberna */, TZ_W_REC_A = 20, TZ_W_REC_B, TZ_W_Q_MENOS, TZ_W_Q_MAIS, TZ_W_PROP, TZ_W_ACEITAR,
	TZ_W_ESCOLHER_A, TZ_W_ESCOLHER_B, TZ_W_CAT0 = 30 /* 30..32 */, TZ_W_ITEM, TZ_W_REI, TZ_W_SEGUINTE, TZ_W_SEL_CRUZ, TZ_W_PARA, TZ_W_SIM, TZ_W_ANTES,
	TZ_W_LINHA = 100 /* 100..: botón principal de la fila i */, TZ_W_LINHA2 = 200 /* segundo botón de la fila i */, TZ_W_LINHA3 = 300, TZ_W_MUNDO = 1000 /* + índice de un objeto del mundo (recoger, vender) */,
};
/* ventanas de negocio: abrir (obj = la taberna, catedral, fábrica, mercado o unidad; TZ_NENHUM busca la del reino o la seleccionada) */
int tz_ui_janela_abrir(TzUi *u, int janela, TzId obj);
TzRect tz_ui_neg_rect(const TzUi *u);
void tz_ui_neg_desenhar(TzUi *u, TzTela *t, TzRect j);
int tz_ui_neg_entrada(TzUi *u, const TzUiEntrada *e);
int tz_ui_neg_acao(TzUi *u, const char *acao, const char *chave, const char *submenu);   /* 1 si el botón de órdenes abrió una ventana */
int tz_ui_neg_pick(TzUi *u, int px, int py);                       /* clic en el mapa esperado por la ventana (u->pick) */
void tz_ui_neg_evento(TzUi *u, const TzEvento *e);
void tz_ui_neg_tic(TzUi *u);
void tz_ui_neg_selecionar_cruzados(TzUi *u);
/* piezas de dibujo de ui_janelas.c que usa ui_negocio.c */
void tz_ui_janela_desenhar(TzUi *u, TzTela *t);
int tz_ui_janela_entrada(TzUi *u, const TzUiEntrada *e);            /* 1 si la ventana se quedó con la entrada */
TzRect tz_ui_janela_rect(const TzUi *u);
/* la línea escrita pasa al historial («Tú: ...») y a chat_saida; extra (o NULL) es una respuesta del sistema */
void tz_ui_chat_linha(TzUi *u, int reino, const char *extra);
void tz_ui_chat_recebido(TzUi *u, const char *texto);              /* una frase de otro reino (la IA con «talk on») */

/* cursores del juego (ui_cursor.c): la forma que toca en la partida («» = la flecha) y su dibujo en el lienzo */
const char *tz_ui_cursor_forma(TzUi *u);
void tz_ui_cursor_desenhar(TzUiSkin *s, TzTela *t, const char *forma, int x, int y);
void tz_ui_cursor_liberar(void);
extern uint32_t tz_ui_cursor_ms;                                    /* reloj de la animación de los cursores (ms) */
int tz_ui_cursor_indicador(TzUiSkin *s, TzTela *t, const char *chave, int slot, uint32_t ms, int bucle, int sx, int sy);

/* ------------------------------------------------------------------ menús principales (ui_menu.c) */
enum {
	TZ_MN_PRINCIPAL = 0, TZ_MN_UM, TZ_MN_CAMPANHAS, TZ_MN_MAPAS, TZ_MN_CONFIG, TZ_MN_CARREGAR, TZ_MN_GUARDAR, TZ_MN_OPCOES,
	TZ_MN_CREDITOS, TZ_MN_SAIR, TZ_MN_PARTIDA /* el de dentro de una partida */,
	TZ_MN_FIM /* fin de la partida (D_ENDGAME) */, TZ_MN_AJUDA /* instrucciones (HELP/HK.TXT) */,
	TZ_MN_ALEAT /* mapa aleatorio (S_SINGLERND, v8.5.5.2) */, TZ_MN_NTELAS
};
enum {
	TZ_MR_NADA = 0, TZ_MR_JOGAR, TZ_MR_CAMPANHA, TZ_MR_CARREGAR, TZ_MR_GUARDAR, TZ_MR_SAIR, TZ_MR_CONTINUAR, TZ_MR_REINICIAR, TZ_MR_RENDIR /* v8.5.6: el menú de la partida pide la ventana de rendición */,
	TZ_MR_SEGUINTE /* fin: la misión siguiente */, TZ_MR_REPETIR /* fin: otra vez la misma */, TZ_MR_ABANDONAR /* fin: al menú principal */,
};

typedef struct {
	char titulo[64];
	char fich[200];                      /* fichero del mapa o de la campaña (relativo a la instalación) */
	char dentro[100];
	int jogadores_min, jogadores_max;
	const char *descricao;               /* texto de la campaña o de la misión (lo guarda el llamador) o NULL */
	int campanha, indice;                /* misiones: campaña y número de la misión en ella */
	int disponivel;                      /* misiones: alcanzada o inicial */
} TzMnItem;

typedef struct {                          /* opciones de la escaramuza (sp_setupmap) */
	int jogadores, populacao, dificuldade, recursos, vitoria, tipo;
	int vitoria_limite;                   /* D667: minutos (victoria por tiempo: 30 a 180 de 30 en 30) o puntos (por puntos: 200 a 2000 de 200 en 200) */
	int sem_nevoa, explorado;
	int raca[8];                          /* civilización del reino i (0 al azar, 1 europeo, 2 árabe, 3 asiático) */
	int equipe[8];                        /* 0 solo, 1..4 equipo (en el mapa aleatorio) */
} TzMnConfig;

/* pantalla del mapa aleatorio (S_SINGLERND de menu.rs, D435): lo que elige la persona; jogo.c lo pasa a TzAleatorio.
 * c lleva las reglas y los reinos (jugadores, civilización y equipo de cada uno, victoria, población, dificultad, recursos
 * iniciales 0..2, niebla); lado es un índice en tz_mn_lados. */
typedef struct {
	int lado;                             /* 0..6: 64, 96, 128, 192, 256, 384, 512 */
	int terreno;                          /* 0 al azar, 1 hierba, 2 verano, 3 nieve, 4 desierto */
	int tipo;                             /* 0 al azar, 1 archipiélagos, 2 islas, 3 continente, 4 lagos, 5 tierra */
	int recursos_mapa;                    /* minas del mapa: 0 pocas, 1 normales, 2 muchas */
	int guardado, animais, itens, portas, penhascos;   /* penhascos: montañas (v8.5.6, aleatorio.c montanhas) */
	unsigned long long semente;
	TzMnConfig c;
	/* D470: el comportamiento de la IA de cada reino («COMPORTAMIENTO IA», 0x48a060: un guion de DATA/AI/AI.INI, «» = el de
	 * siempre) y la rendición de la IA (AIRESIGN, 0x5cf6d4) */
	char ia[8][33];
	int rendicao;
} TzMnAleat;
extern const int tz_mn_lados[7];
extern const char *const tz_mn_biomas[4];
int tz_mn_aleat_limite(int lado_idx);                  /* reinos que admite el tamaño (ReTzar random_player_limit: 4, 6 u 8) */
int tz_mn_aleat_tipo_ok(int lado_idx, int tipo);       /* tipos de geografía que admite el tamaño (random_kind_allowed) */
void tz_mn_aleat_padrao(TzMnAleat *a);
void tz_mn_aleat_normalizar(TzMnAleat *a);             /* mete todo en rango (jugadores según el tamaño, tipo permitido...) */
int tz_mn_aleat_texto(const TzMnAleat *a, char *out, size_t n);       /* una línea para tzar.cfg */
int tz_mn_aleat_de_texto(const char *t, TzMnAleat *a);                /* 0 si se leyó; si no, a queda como estaba */

typedef struct {
	char nome[64], data[40];
} TzMnGuardado;

typedef struct {
	TzUiSkin *skin;
	int w, h;
	int tela;                             /* TZ_MN_* */
	int pilha[8]; int npilha;
	int sobre, prem;                      /* widget bajo el ratón y el pulsado (-1 ninguno) */
	int mx, my;
	TzMnItem *campanhas; int ncampanhas;  /* las seis campañas */
	TzMnItem *mapas; int nmapas;          /* mapas sueltos y de la instalación */
	TzMnGuardado *guardados; int nguardados;
	int campanha_sel, mapa_sel, guardado_sel, rolo;
	TzMnConfig cfg;
	TzMnAleat aleat;                      /* pantalla del mapa aleatorio (se recuerda en tzar.cfg) */
	int ampliada;                         /* mapa aleatorio: la vista previa ampliada sobre la pantalla (un clic la cierra) */
	int aleat_mudou;                      /* 1 = la persona cambió algo: el llamador lo guarda y lo pone a 0 */
	TzMnAleat res_aleat;                  /* TZ_MR_JOGAR en el mapa aleatorio (res_indice -1): lo elegido */
	/* D470: la ventana «COMPORTAMIENTO IA» sobre el mapa aleatorio y los guiones de DATA/AI/AI.INI ([scripts], nombre=fichero) */
	int escolher_ia, ia_sel;              /* fila que se elige (1..7; 0 = ventana cerrada) y el guion marcado */
	int ia_lido, nia, rendicao_oferecida; /* rendicao_oferecida: hay IMAGES/AIRESIGN.BMP y DATA/AI/RESIGN.AI */
	char ia_nome[24][48], ia_fich[24][33];
	char nome_guardar[32]; int editando;
	int volume_som, volume_musica;        /* 0-100, tela de opciones */
	/* resultado: cuando acao != 0 el llamador lo atiende y lo pone a 0 */
	int acao, res_indice;
	TzMnConfig res_cfg;
	char res_nome[32];
	/* lista de misiones de las campañas (todas; TzMnItem.campanha dice de cuál) */
	TzMnItem *missoes; int nmissoes;
	int missao_sel;                       /* índice en missoes (-1 ninguna) */
	int res_missao;                       /* TZ_MR_CAMPANHA: número de la misión en la campaña */
	/* opciones de pantalla (pantalla Opciones): op_mudou = 1 cuando el jugador cambió algo; el llamador las aplica */
	TzOpcoes op; int op_mudou;
	const TzImg *previa;                  /* minimapa del mapa elegido (escaramuza; lo pone el llamador, puede ser NULL) */
	/* fin de la partida (TZ_MN_FIM) */
	int fim_ganhou, fim_seguinte;         /* ganó; hay misión siguiente */
	char fim_resumo[8][160]; uint32_t fim_cor[8]; int nfim_resumo;   /* tiempo y estadísticas de cada reino */
	/* instrucciones y créditos (se leen de los datos la primera vez) */
	char **ajuda; int najuda, ajuda_lido;
	char **creditos; uint8_t *creditos_estilo; int ncreditos, creditos_lido;
	uint32_t agora_ms, creditos_ms0;
} TzMenu;

void tz_menu_iniciar(TzMenu *m, TzUiSkin *s, int w, int h);
void tz_menu_liberar(TzMenu *m);
void tz_menu_ir(TzMenu *m, int tela);
void tz_menu_entrada(TzMenu *m, const TzUiEntrada *e);
void tz_menu_desenhar(TzMenu *m, TzTela *t);
void tz_menu_tic(TzMenu *m, uint32_t ms);                           /* reloj (créditos animados) */
void tz_menu_redimensionar(TzMenu *m, int w, int h);
/* rectángulos de los botones de la pantalla actual (para las pruebas); devuelve cuántos */
int tz_menu_botoes(const TzMenu *m, TzRect *out, char rotulos[][64], int max);

#endif
