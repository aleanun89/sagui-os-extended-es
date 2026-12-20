// SPDX-License-Identifier: GPL-3.0-only
/* motor.c - motor de páginas do Cipó.
 *
 * 1. HTML vira árvore (regras de fechamento implícito do HTML comum).
 * 2. CSS: folha padrão + <style> + <link> + style="", seletores compostos com
 *    descendente/filho/irmão, especificidade, !important, var(), @media.
 * 3. Layout: bloco (margens que colapsam entre irmãos), inline com quebra de
 *    linha e alinhamento, inline-block, float, flex (linha/coluna, wrap, grow,
 *    shrink, justify, align, gap), grid (colunas px/fr/%/repeat, span), tabela
 *    (colunas por conteúdo, colspan), position relative/absolute/fixed.
 * 4. Pintura: lista de comandos (fundo, borda, texto, imagem) com recorte.
 *
 * Fonte: a 8x16 do sistema, escalada pelo font-size (largura = tamanho / 2).
 * Só inteiros. */
#include "web.h"
#include "motor.h"

extern const unsigned char fonte_sagui[256][16];

/* ================================================================ memória */

typedef struct bloco_m { struct bloco_m *prox; int usado, cap; } bloco_m;

struct motor;
static void *m_novo(struct motor *m, int n);

/* ================================================================ tipos */

enum { D_NONE, D_BLOCK, D_INLINE, D_IBLOCK, D_FLEX, D_IFLEX, D_GRID, D_TABLE, D_ROW, D_CELL, D_LIST, D_CONTENTS, D_ROWGROUP, D_CAPTION };
enum { P_STATIC, P_RELATIVE, P_ABSOLUTE, P_FIXED, P_STICKY };
enum { U_AUTO, U_PX, U_PCT, U_EM, U_REM, U_VW, U_VH, U_NONE, U_FR, U_MAXC, U_MINC, U_FIT,
       U_CALC };   /* D271: calc() com % e px juntos: v = (décimos de %) << 16 | (px & 0xFFFF) */
#define CALC_PCT(v) ((int)((int32_t)(v) >> 16) * 10)        /* a parte percentual, x100 */
#define CALC_PX(v)  ((int)(int16_t)((v) & 0xFFFF))

/* D488: sem bytes de enchimento (packed): o remaquetado incremental compara estilos com memcmp, e o
 * enchimento de uma medida copiada da pilha tinha lixo (o estilo parecia mudar sempre). */
typedef struct __attribute__((packed)) { int32_t v; uint8_t u; } medida_t;   /* v em 1/100 para EM/REM/PCT/VW/VH/FR */

/* Filtro CSS (propriedade filter). Aplicado na pintura: escala de cinza,
 * brilho, opacidade e desfoque. "ativo" distingue "sem filtro" de um filtro
 * que vale zero (grayscale(0), opacity(0)). */
typedef struct {
    uint8_t ativo;                          /* 1 = há filtro */
    uint8_t tem_cinza, tem_brilho, tem_opac;
    uint8_t cinza;                          /* 0..255 (0 = cor) */
    uint8_t brilho;                         /* x100 (100 = normal) */
    uint8_t opac;                           /* x255 (255 = opaco) */
    int16_t desf;                           /* desfoque em px */
} filtro_t;

/* O filtro em vigor durante o achatamento (o do elemento, herdado do
 * contentor). Os comandos de pintura guardam uma cópia dele. */
static filtro_t filtro_atual;

#define MAX_TRILHAS 32

/* Transições CSS: quantas transições declara cada elemento e quantos
 * valores (casas) cada uma guarda. */
#define TRANS_MAX 4
#define TRANS_V 8

typedef struct {
    uint8_t display, position, flutua, limpa, branco, alinha, peso, italico, sublinha, risca, maiusc;
    uint8_t lista, visivel, corta, caixa_borda, dir, quebra, justifica, alinha_itens, alinha_si, alinha_conteudo;
    uint8_t vert;
    uint8_t tfixa;               /* table-layout: fixed (D489) */
    uint8_t bst[4];              /* estilo de cada borde (cima, direita, baixo, esquerda): 0 sólido, 1 dashed, 2 dotted, 3 double (D489) */
    uint8_t ovx, ovy;            /* overflow-x/y: 0 visible, 1 hidden/clip, 2 auto, 3 scroll (D489) */
    medida_t larg, alt, min_l, max_l, min_a, max_a, base;
    uint8_t css_larg, css_alt;   /* o CSS (e não o atributo) mandou na largura/altura */
    medida_t marg[4], pad[4], pos[4];   /* top right bottom left */
    int16_t borda[4]; uint32_t cor_borda[4];
    int16_t raio;
    int16_t tam;                        /* font-size em px */
    medida_t linha;                     /* line-height: U_AUTO = normal, U_NONE = número x100 */
    uint32_t cor, fundo;                /* fundo: 0 = transparente, senão cor | 0xFF000000 */
    int16_t cresce, encolhe, ordem;     /* x100 */
    medida_t vao_l, vao_c;              /* row-gap, column-gap */
    uint8_t n_col; medida_t col[MAX_TRILHAS]; uint8_t col_rep_auto;
    int8_t g_ini, g_span, g_lin, g_lspan;
    const char *areas;      /* grid-template-areas (texto cru) */
    const char *area;       /* grid-area: nome */
    uint8_t opaco0;         /* opacity: 0 */
    uint8_t opac;           /* opacity x 255 (255 = opaco) */
    const char *bg_url;     /* background-image: url() */
    const char *mask_url;   /* mask-image: url() */
    const char *grad;       /* background(-image): linear-/radial-gradient(...) (texto) */
    const char *conteudo;   /* content */
    const char *bg_pos;     /* background-position (texto; % depende da caixa e da imagem) */
    const char *bg_px, *bg_py;          /* background-position-x / -y */
    const char *bg_size;    /* background-size (texto) */
    uint8_t bg_rep;         /* background-repeat: x | y << 2; 0 repeat, 1 no-repeat, 2 space, 3 round */
    uint8_t mascara;        /* mask-image: o fundo é a cor de um ícone que não desenhamos */
    int16_t z; uint8_t z_def;           /* z-index; z_def = não é auto */
    const char *tf_txt;                 /* transform (texto; resolvido no achatamento, % depende da caixa) */
    int8_t fam;                         /* font-family: família de @font-face, -1 = fonte do sistema */
    uint16_t pesonum;                   /* font-weight numérico (1..1000); peso = pesonum >= 600 */
    uint16_t largura;                   /* font-stretch em décimos de % (1000 = normal) */
    const char *fvs;                    /* font-variation-settings (texto), NULL = normal */
    int16_t ls64;                       /* letter-spacing em 1/64 px (herdado; em vira px no elemento que declara) */
    uint8_t generica;                   /* família genérica da lista: 0 sans-serif, 1 serif, 2 monospace */
    const char *svg_fill, *svg_stroke, *svg_sw;   /* fill/stroke/stroke-width do CSS (herdados; vão para o <svg>) */
    uint8_t esp_cel;                    /* border-spacing + 1 (herdado); 0 = não declarado */
    uint8_t colapsa;                    /* border-collapse: collapse (herdado) */
    const char *filtro;                 /* filter: o valor cru */
    filtro_t fil;                       /* filter: o filtro já analisado */
    const char *an_nome, *an_dur, *an_iter, *an_delay, *an_preenche;   /* animation */
    /* transition (e as formas longas): a declaração de cada elemento. A
     * cascata volta a calculá-la de cada vez; o que está a correr vive no
     * motor (ver trans_m). */
    uint8_t n_tr;
    struct { uint8_t prop, ease; uint16_t dur; int16_t delay; } tr[TRANS_MAX];
    /* D271 */
    const char *sombra;                 /* box-shadow (texto; lido na pintura) */
    const char *sombra_txt;             /* text-shadow (herdado) */
    int16_t contorno, contorno_des;     /* outline: largura (0 = sem) e outline-offset */
    uint32_t cor_contorno;              /* 0 = currentColor */
    uint8_t contorno_sem;               /* outline-style: none */
    uint8_t encaixe;                    /* object-fit: 0 fill, 1 contain, 2 cover, 3 none, 4 scale-down */
    const char *encaixe_pos;            /* object-position (texto) */
    int16_t razao_l, razao_a;           /* aspect-ratio: largura / altura (x100); 0 = auto */
    medida_t recuo;                     /* text-indent (herdado) */
    int16_t esp_pal;                    /* word-spacing em px (herdado) */
    uint8_t parte;                      /* overflow-wrap: anywhere/break-word ou word-break: break-all (herdado) */
    uint32_t cor_deco; uint8_t tem_cor_deco;   /* text-decoration-color */
    uint8_t n_lin; medida_t lin[8];     /* grid-template-rows */
    medida_t lin_auto;                  /* grid-auto-rows */
    uint8_t fluxo_col;                  /* grid-auto-flow: column */
    uint8_t just_itens, just_si;        /* justify-items / justify-self: 0 stretch, 1 start, 2 center, 3 end */
    int8_t g_lfim;                      /* grid-row-end (linha) */
} estilo_t;

typedef struct atr { char *nome, *valor; struct atr *prox; } atr_t;

/* D680: propiedades personalizadas de un nodo en una tabla hash (direccionamiento abierto, nome == NULL = libre).
 * Guarda solo la declaración ganadora de la cascada para cada nombre; antes era una lista que crecía en cada
 * cascada (no se vaciaba) y se recorría entera con un strlen por entrada en cada var(). */
typedef struct var_m { const char *nome, *valor; const void *d; unsigned h; int tn, espec, ordem; } var_m_t;

typedef struct no_m {
    uint8_t texto;                  /* 1 = nó de texto */
    uint8_t txt_oculto;             /* texto suelto de un <details> cerrado: no se maqueta (D680; un texto sin cascada tiene display 0) */
    char tag[12];
    char *t; int nt;                /* texto */
    atr_t *atr;
    const char *id, *classe;
    struct no_m *pai, *filho, *ult, *prox, *ant;
    estilo_t e;
    var_m_t *vars; int n_vars, cap_vars;    /* propiedades personalizadas (D680) */
    int img;                        /* índice em imagens, -1 */
    int alvo;                       /* alvo de clique herdado (link) */
    /* layout: caixa de borda, em coordenadas da página */
    int x, y, l, a;
    int ml, mr, mt, mb;             /* margens resolvidas */
    int bl[4], pl[4];               /* borda e padding resolvidos */
    int max_c, min_c;               /* medidas intrínsecas (cache), -1 = não medido */
    struct frag *frags, *frags_fim;  /* linhas de texto deste bloco */
    int ordem_doc;
    int dom;                        /* identificador do nó no DOM (D160) */
    uint8_t js_clique;              /* o elemento tem um tratador de clique (D160) */
    uint8_t sujo;                   /* D488: o que mudou desde o último layout (SJ_*, motor_dom.h) */
    int colapso;                    /* margem de cima do primeiro filho que vazou para fora */
    uint8_t pseudo;                 /* nó gerado por ::before/::after */
    struct no_m *ps[2];
    int bg_img;                     /* índice da imagem de fundo, -1 */
    int mask_img;                   /* índice da imagem da máscara, -1 */
    int rol_x, rol_y;               /* desplazamiento propio de un bloque con overflow auto/scroll/hidden (D489); persiste entre maquetaciones */
    int rmax_x, rmax_y;             /* lo máximo que se puede desplazar (se calcula al pintar) */
    int ax, ay; uint8_t pintado;    /* posição final (depois de posicionados e relativos), para o JavaScript */
    int alt_def;                    /* altura do conteúdo + 1 quando definida (base de height:%); 0 = auto */
    /* animação: o estilo da cascata (base) e a geração a que pertence */
    uint32_t anim_cor, anim_fundo, anim_borda[4];
    uint8_t anim_opac, anim_opaco0;
    uint32_t anim_gen;
} no_m;

/* Uma transição a correr: o nó, a propriedade e os dois valores (de onde se
 * sai e para onde se vai). O valor de cada propriedade vive em até
 * TRANS_V casas: cores (0xRRGGBB), números (x100) ou medidas (valor e
 * unidade). */
typedef struct {
    no_m *no;
    uint8_t prop, ease, ativo;
    uint16_t dur;
    int16_t delay;
    uint32_t inicio;
    int32_t de[TRANS_V], para[TRANS_V];
} trans_m;

static no_m *proximo_no(no_m *n);   /* a árvore toda, em ordem de documento */
static void dom_gerado(no_m *n);     /* marca um nó gerado (não é elemento do DOM, D161) */
static void filtro_analisar(const char *v, filtro_t *f);   /* filter: grayscale, brightness, opacity, blur */

/* ================================================================ CSS */

#define MAX_COMP 8
typedef struct {
    char tag[12];
    const char *id;
    const char *classes[6]; int nc;
    const char *atr_nome[3], *atr_valor[3]; char atr_op[3]; int na;
    uint8_t primeiro, ultimo, nunca, raiz, vazio;
    int nth_a, nth_b; uint8_t tem_nth;
    char comb;          /* combinador À ESQUERDA deste composto: ' ', '>', '+', '~', 0 */
    const char *nao_tag, *nao_classe;
    uint8_t pseudo;     /* 1 ::before, 2 ::after */
    /* D271: mais contas de posição (:nth-last-child, :nth-of-type, :first-of-type...),
     * estado de formulário e as pseudoclasses que levam uma lista de seletores */
    struct { int16_t a, b; uint8_t modo; } nth2[3]; uint8_t n_nth2;   /* modo: 1 = a contar do fim, 2 = só os do mesmo tipo */
    uint8_t estado;     /* E_CHECKED... */
    uint8_t atr_ci;     /* bit i: o atributo i compara sem distinguir maiúsculas ([a="v" i]) */
    struct subsel *subs;
    int16_t espec_extra;   /* especificidade (x100) que somam as pseudoclasses novas */
} composto_t;
enum { E_CHECKED = 1, E_DISABLED = 2, E_ENABLED = 4, E_REQUIRED = 8, E_OPTIONAL = 16 };

typedef struct seletor {
    composto_t c[MAX_COMP]; int n;
    int espec;
} seletor_t;
/* :is(), :where(), :not() e :has(): a lista de seletores do argumento */
enum { SUB_IS = 1, SUB_NOT, SUB_HAS };
typedef struct subsel { uint8_t tipo; char comb[8]; seletor_t *s; int n; struct subsel *prox; } subsel_t;

typedef struct { int prop; const char *valor; uint8_t importante; } decl_t;

/* Animações CSS: @keyframes com os seus quadros (percentagens) e as
 * declarações de cada um. */
typedef struct { int pct; decl_t *d; int nd; } quadro_m;
typedef struct { char *nome; quadro_m *q; int nq, cap; } anim_m;

typedef struct {
    seletor_t sel;
    decl_t *d; int nd;
    int ordem;
    bool camada;           /* dentro de @layer: pierde frente a cualquier regla de autor sin capa (cascada de capas, simplificada) */
} regra_m;

typedef struct { const char *chave; unsigned h; int *regras; int n, cap; } balde_t;

/* ================================================================ pintura */

enum { C_RET, C_BORDA, C_TEXTO, C_IMG, C_LINHA, C_POLY, C_IMGR, C_NADA, C_MASK, C_GRUPO, C_GRUPO_FIM, C_TEXTOR, C_GRAD, C_TELA, C_BLUR };
typedef struct {
    uint8_t tipo, peso, italico, sublinha;
    int16_t tam, raio;
    int x, y, l, a;
    uint32_t cor;
    const char *t; int nt;
    int img;
    int cx0, cy0, cx1, cy1;     /* recorte */
    int16_t bw[4]; uint32_t bc[4]; uint8_t bst[4];
    struct ctx_m *ctx; uint16_t b; int seq;   /* ordem de pintura: contexto de empilhamento, camada nele, ordem do documento */
    uint8_t alfa;   /* C_GRUPO: opacidade do grupo */
    fonte_t *fo;    /* fonte da web do texto, ou NULL (bitmap) */
    int px4[4], py4[4];     /* C_POLY: quadrilátero girado (x, y em 1/16 px) */
    int32_t q[6]; int ol, oa;  /* C_IMGR: tela -> imagem (16.16) e tamanho original */
    struct grad_m *grad;       /* C_GRAD */
    int cam;        /* 0 ou índice+1 em camadas (fixed/sticky seguem a rolagem) */
    int16_t ls64;   /* C_TEXTO: letter-spacing (1/64 px) */
    struct no_m *no;      /* nó a que o comando pertence (a animação muda a cor) */
    uint8_t fonte;   /* 1 = fundo do nó, 2 = borda do nó, 3 = cor do texto */
    filtro_t fil;    /* filtro a aplicar na pintura */
} cmd_t;

/* Contexto de empilhamento (CSS 2.1, Apêndice E). real = 0: pseudo-contexto
 * (posicionado sem z-index, float): pinta junto, mas os descendentes que criam
 * contexto ou são posicionados vão para o contexto real de cima. */
typedef struct ctx_m { struct ctx_m *pai; uint16_t b; int seq, prof; uint8_t real; } ctx_m;
typedef struct { int x, y, l, a; int alvo; ctx_m *ctx; uint16_t b; int seq; int cam; int cl[4]; } regiao_t;
/* Un bloque con overflow que se desplaza (D489): su caja de padding en coordenadas de la página, el
 * hueco de las barras y el recorte con que se pintó, para la rueda y el arrastre de las barras. */
typedef struct { struct no_m *n; int x, y, l, a; int cl[4]; int bv, bh; int tv0, tv1, th0, th1; int ctx_prof; } rolavel_t;
#define ROL_MAX 128
#define BARRA_L 12
/* fixed: desloca pela rolagem; sticky: desloca até prender no topo, sem sair do pai */
typedef struct { uint8_t fixo; int y0, topo, lim; } camada_t;

#define MAX_IMGS_M 400   /* imágenes distintas por página (as.com pasa de 300; antes 96 y el fondo de la cabecera quedaba fuera) */
typedef struct { char *url; uint32_t *px; int l, a; uint8_t tentou, alfa, prio;
                 const char *svg; int svg_n, nl, na;   /* SVG: o texto (rasteriza no tamanho exibido) e o tamanho natural */
                 /* D681: de un mapa de bits se guardan también los bytes del archivo; los píxeles (px, l x a) se
                  * reducen al tamaño con que se muestran y se liberan cuando la imagen lleva lejos de la vista y
                  * hace falta memoria: se vuelven a decodificar al pintarla. nl x na es el tamaño natural. */
                 uint8_t *dados; unsigned n_dados; int quer_l, quer_a, dist; } imagem_m;
/* D681: el tamaño natural (el de los píxeles si aún no se ha guardado) y si hay algo que pintar */
static inline int img_nl(const imagem_m *im) { return im->nl > 0 ? im->nl : im->l; }
static inline int img_na(const imagem_m *im) { return im->na > 0 ? im->na : im->a; }
static inline bool img_tem(const imagem_m *im) { return im->px || im->dados; }
bool svg_tamanho(const char *xml, int n, int *l, int *a);
uint32_t *svg_rasterizar(const char *xml, int n, int l, int a, uint32_t cor);

/* D488: o que o DOM mutável guarda entre a mudança e o layout (motor_dom.h). */
#define DOM_SUJOS_MAX 64
#define DOM_CADEIA 24
typedef struct { struct no_m *no; int n, y0, y1; struct { struct no_m *no; int x, y, l, a; uint8_t pint; } c[DOM_CADEIA]; } dom_sujo_t;

struct motor {
    motor_ganchos_t g;
    int zoom;               /* zoom de esta página en % (0 = 100), D489 */
    bloco_m *blocos;
    no_m *raiz, *corpo;
    int qtd_nos;
    char url[600];
    char titulo[128];
    regra_m *regras; int n_regras, cap_regras;
    balde_t *baldes; int cap_baldes, n_baldes;   /* índice de reglas por id, clase, etiqueta o atributo (crece, D680) */
    int *univ; int n_univ, cap_univ;
    cmd_t *cmds; int n_cmds, cap_cmds;
    regiao_t *regs; int n_regs, cap_regs;
    rolavel_t rols[ROL_MAX]; int n_rols;
    int arr_n, arr_ini;     /* barra que se arrastra: índice en rols y desplazamiento de partida; -1 si no */
    bool arr_v; int arr_p0;
    motor_alvo_t *alvos; int n_alvos, cap_alvos;
    imagem_m imgs[MAX_IMGS_M]; int n_imgs;
    int vw, vh;
    int altura;
    uint32_t fundo;
    int clip[4];
    int folhas;
    bool sem_esconder;      /* ignora display:none do autor (páginas que só aparecem por JS) */
    camada_t cams[64]; int n_cams;
    /* @font-face: famílias (nome) e faces (url, peso, itálico, fonte carregada) */
    char fams[16][40]; int n_fams;
    struct { int8_t fam; uint8_t peso, italico, tentou; char *url; fonte_t *f;
             uint16_t p_min, p_max, l_min, l_max;   /* faixas do @font-face: peso, largura (décimos de %) */
             uint8_t quer;                          /* o casamento de fontes escolheu esta face: baixar */
             fonte_t *obl;                          /* itálico sintético desta face */
             struct { uint16_t w, l; unsigned fvs; fonte_t *f; } inst[24]; int n_inst; } faces[40]; int n_faces;
    unsigned fam_usada;     /* famílias que algum texto pediu (motor_imagens baixa as fontes delas) */
    int rolagem;            /* y da última pintura (para fixed/sticky nos cliques) */
    no_m *foco;             /* campo de texto com foco */
    char foco_val[1024];    /* o valor dele (o atributo value aponta para cá) */
    anim_m *anims; int n_anims, cap_anims;   /* @keyframes */
    trans_m *trans; int n_trans, cap_trans;  /* transições a correr (transition) */
    uint32_t ger_estilo;    /* geração do estilo da cascata (muda quando a cascata corre) */
    unsigned ms_anim;       /* o instante atual (ms) */
    bool tick_ativo;        /* motor_tick já foi chamado */
    bool rol_def;           /* motor_rolagem foi chamado: a pintura em faixas usa essa rolagem para fixed/sticky (D271) */
    bool recascata;         /* o JavaScript mudou atributos ou texto: a cascata corre outra vez no próximo layout (D271) */
    /* D488: o DOM mutável e o remaquetado incremental (motor_dom.h) */
    struct no_m **dom_tab; int dom_cap;      /* id do DOM -> nó */
    bool css_has, css_irmao;                 /* a folha tem :has() / combinadores + e ~ */
    bool inc_ok, inc_desligado, faixa_toda;
    int ult_larg, ult_sig, inc_medidas, inc_ult_nos, inc_ult_medidas, faixa_y0, faixa_y1;
    dom_sujo_t sujos[DOM_SUJOS_MAX]; int n_sujos;
    struct contexto_livre *ctx_livres;       /* D681: contextos de floats de fluxo() para reusar */
    bloco_m *frag_blocos, *frag_atual;       /* D681: los fragmentos de línea, fuera de la arena (se reusan) */
};

/* ================================================================ arena */

static void *m_novo(struct motor *m, int n)
{
    n = (n + 7) & ~7;
    bloco_m *b = m->blocos;
    if (!b || b->usado + n > b->cap) {
        int cap = n > 60000 ? n : 65536 - (int)sizeof(bloco_m);
        b = aloca(sizeof(bloco_m) + (size_t)cap);
        if (!b) return NULL;
        b->prox = m->blocos; b->usado = 0; b->cap = cap;
        m->blocos = b;
    }
    void *p = (char *)(b + 1) + b->usado;
    b->usado += n;
    memset(p, 0, (size_t)n);
    return p;
}

static char *m_dup(motor_t *m, const char *s, int n)
{
    char *d = m_novo(m, n + 1);
    if (!d) return (char *)"";
    memcpy(d, s, (size_t)n);
    d[n] = 0;
    return d;
}

static bool crescer_v(motor_t *m, void **p, int *cap, int n, int item)
{
    if (n <= *cap) return true;
    int nc = *cap ? *cap * 2 : 64;
    while (nc < n) nc *= 2;
    void *q = m_novo(m, nc * item);
    if (!q) return false;
    if (*cap) memcpy(q, *p, (size_t)(*cap) * (size_t)item);
    *p = q; *cap = nc;
    return true;
}

/* ================================================================ texto */

static char minusc(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static bool eh_letra(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static bool eh_dig(char c) { return c >= '0' && c <= '9'; }
static bool eh_esp(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
static bool igual_n(const char *a, const char *b, int n)
{
    for (int i = 0; i < n; i++) if (minusc(a[i]) != minusc(b[i])) return false;
    return true;
}
static bool igual(const char *a, const char *b) { return compara_texto(a, b) == 0; }
static bool strstr_m(const char *s, const char *t)
{
    int n = (int)tam_texto(t);
    for (; *s; s++) if (igual_n(s, t, n)) return true;
    return false;
}


static const struct { const char *n; uint16_t c; } ents[] = {
    {"amp",'&'},{"lt",'<'},{"gt",'>'},{"quot",'"'},{"apos",'\''},{"nbsp",0xA0},{"copy",0xA9},{"reg",0xAE},
    {"middot",0xB7},{"bull",0x2022},{"hellip",0x2026},{"ndash",0x2013},{"mdash",0x2014},{"rsquo",0x2019},
    {"lsquo",0x2018},{"ldquo",0x201C},{"rdquo",0x201D},{"laquo",0xAB},{"raquo",0xBB},{"euro",0x20AC},
    {"aacute",0xE1},{"eacute",0xE9},{"iacute",0xED},{"oacute",0xF3},{"uacute",0xFA},{"atilde",0xE3},
    {"otilde",0xF5},{"ccedil",0xE7},{"acirc",0xE2},{"ecirc",0xEA},{"ocirc",0xF4},{"agrave",0xE0},
    {"Aacute",0xC1},{"Eacute",0xC9},{"Iacute",0xCD},{"Oacute",0xD3},{"Uacute",0xDA},{"Atilde",0xC3},
    {"Ccedil",0xC7},{"times",0xD7},{"deg",0xB0},{"uuml",0xFC},{"ouml",0xF6},{"auml",0xE4},{"szlig",0xDF},
    {"rarr",0x2192},{"larr",0x2190},{"trade",'T'},{"shy",0},{"zwj",0},{"zwnj",0},{"thinsp",' '},{"ensp",' '},{"emsp",' '},
};

/* Decodifica entidades em d (no lugar); devolve o novo tamanho. */
static int entidades(char *d, int n)
{
    int k = 0;
    for (int i = 0; i < n;) {
        if (d[i] != '&') { d[k++] = d[i++]; continue; }
        int j = i + 1;
        uint32_t c = 0;
        bool ok = false;
        if (j < n && d[j] == '#') {
            j++;
            bool hx = j < n && (d[j] == 'x' || d[j] == 'X');
            if (hx) j++;
            int ini = j;
            while (j < n && j - ini < 8 && (eh_dig(d[j]) || (hx && ((d[j] | 32) >= 'a' && (d[j] | 32) <= 'f')))) {
                c = c * (hx ? 16 : 10) + (uint32_t)(eh_dig(d[j]) ? d[j] - '0' : (d[j] | 32) - 'a' + 10);
                j++;
            }
            ok = j > ini;
        } else {
            int ini = j;
            while (j < n && j - ini < 10 && (eh_letra(d[j]) || eh_dig(d[j]))) j++;
            for (unsigned e = 0; e < sizeof ents / sizeof ents[0]; e++)
                if ((int)tam_texto(ents[e].n) == j - ini && memcmp(ents[e].n, d + ini, (size_t)(j - ini)) == 0) { c = ents[e].c; ok = true; break; }
        }
        if (!ok) { d[k++] = d[i++]; continue; }
        if (j < n && d[j] == ';') j++;
        if (c && c <= 0x10FFFF) k += utf8_por(d + k, c);   /* cabe: a entidade é sempre mais longa que o UTF-8 dela */
        i = j;
    }
    return k;
}

/* ================================================================ URL */

static void juntar(const char *base, const char *rel, char *s, int max)
{
    while (*rel == ' ') rel++;
    if (comeca_com(rel, "http://") || comeca_com(rel, "https://") || comeca_com(rel, "data:") ||
        comeca_com(rel, "javascript:") || comeca_com(rel, "mailto:") || comeca_com(rel, "sagui-js:")) { copia_texto(s, rel, (size_t)max); return; }
    const char *esq = acha_char(base, ':');
    if (rel[0] == '/' && rel[1] == '/') {
        int k = esq ? (int)(esq - base) + 1 : 0;
        if (k > max - 1) k = max - 1;
        memcpy(s, base, (size_t)k); s[k] = 0;
        junta_texto(s, rel, (size_t)max);
        return;
    }
    const char *host = esq && esq[1] == '/' && esq[2] == '/' ? esq + 3 : base;
    const char *barra = acha_char(host, '/');
    int fim_host = barra ? (int)(barra - base) : (int)tam_texto(base);
    if (rel[0] == '/') {
        if (fim_host > max - 1) fim_host = max - 1;
        memcpy(s, base, (size_t)fim_host); s[fim_host] = 0;
        junta_texto(s, rel, (size_t)max);
        return;
    }
    if (rel[0] == '?' || rel[0] == '#') {
        int k = 0;
        while (base[k] && base[k] != (rel[0] == '?' ? '?' : '#') && !(rel[0] == '?' && base[k] == '#')) k++;
        if (k > max - 1) k = max - 1;
        memcpy(s, base, (size_t)k); s[k] = 0;
        junta_texto(s, rel, (size_t)max);
        return;
    }
    /* relativo à pasta */
    int k = (int)tam_texto(base);
    for (int i = fim_host; base[i]; i++) if (base[i] == '?' || base[i] == '#') { k = i; break; }
    int ult = fim_host;
    for (int i = fim_host; i < k; i++) if (base[i] == '/') ult = i + 1;
    if (ult == fim_host) { if (ult > max - 2) ult = max - 2; memcpy(s, base, (size_t)ult); s[ult++] = '/'; s[ult] = 0; }
    else { if (ult > max - 1) ult = max - 1; memcpy(s, base, (size_t)ult); s[ult] = 0; }
    junta_texto(s, rel, (size_t)max);
    /* normaliza "/./" e "/pasta/../" no caminho (antes de ? e #) */
    int fim = (int)tam_texto(s);
    for (int i = fim_host; s[i]; i++) if (s[i] == '?' || s[i] == '#') { fim = i; break; }
    char *c = s + fim_host;
    int n = fim - fim_host, kk = 0;
    char tmp[600];
    for (int i = 0; i < n && kk < (int)sizeof tmp - 1;) {
        if (c[i] == '/' && i + 2 <= n && c[i + 1] == '.' && (i + 2 == n || c[i + 2] == '/')) { i += 2; continue; }
        if (c[i] == '/' && i + 3 <= n && c[i + 1] == '.' && c[i + 2] == '.' && (i + 3 == n || c[i + 3] == '/')) {
            while (kk > 0 && tmp[kk - 1] != '/') kk--;
            if (kk > 0) kk--;
            i += 3;
            continue;
        }
        tmp[kk++] = c[i++];
    }
    if (kk == 0) tmp[kk++] = '/';
    tmp[kk] = 0;
    char resto[600];
    copia_texto(resto, s + fim, sizeof resto);
    s[fim_host] = 0;
    junta_texto(s, tmp, (size_t)max);
    junta_texto(s, resto, (size_t)max);
}

/* ================================================================ HTML */

static const char *const vazios[] = { "area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr", "param", "keygen", 0 };
static const char *const fecham_p[] = { "p", "div", "ul", "ol", "h1", "h2", "h3", "h4", "h5", "h6", "table", "section", "article", "header", "footer", "nav", "form", "pre", "blockquote", "dl", "figure", "main", "aside", "hr", "address", "fieldset", "menu", "details", 0 };

static bool na_lista(const char *t, const char *const *l) { for (; *l; l++) if (igual(t, *l)) return true; return false; }

/* D488: o DOM mutável (motor_dom.h, incluído no fim deste ficheiro) */
enum { SJ_PROPRIO = 1, SJ_ARVORE = 2, SJ_DESC = 4, SJ_LAYOUT = 8 };
static void dom_registrar(motor_t *m, no_m *n);
static no_m *dom_no(motor_t *m, int dom);
static bool dom_na_pagina(motor_t *m, no_m *n);
static void dom_marcar(motor_t *m, no_m *n, uint8_t como);
static void dom_raiz_suja(motor_t *m, no_m *n);
static void css_analisar(motor_t *m);
static void dom_limpar_marcas(no_m *n);
static bool dom_inc_estilo(motor_t *m);
static void dom_limpar_layout(motor_t *m, bool incremental);
static void dom_faixa_calcular(motor_t *m);
static int dom_inc_nos;
static no_m *novo_no(motor_t *m, no_m *pai)
{
    no_m *n = m_novo(m, sizeof(no_m));
    if (!n) return NULL;
    n->img = -1; n->alvo = -1; n->max_c = n->min_c = -1;
    n->ordem_doc = m->qtd_nos++;
    n->dom = n->ordem_doc;      /* o identificador do nó no DOM (D160) */
    dom_registrar(m, n);
    n->pai = pai;
    if (pai) {
        if (pai->ult) { pai->ult->prox = n; n->ant = pai->ult; } else pai->filho = n;
        pai->ult = n;
    }
    return n;
}

const char *atributo_m(const no_m *n, const char *nome)
{
    for (atr_t *a = n->atr; a; a = a->prox) if (igual(a->nome, nome)) return a->valor;
    return NULL;
}

/* D488: innerHTML lê um fragmento para dentro de um elemento (não mexe no <body> da página). */
static bool lendo_fragmento;
static void ler_html_em(motor_t *m, const char *h, int n, no_m *raiz);
static void ler_html_m(motor_t *m, const char *h, int n)
{
    no_m *raiz = novo_no(m, NULL);
    copia_texto(raiz->tag, "#doc", sizeof raiz->tag);
    m->raiz = raiz;
    ler_html_em(m, h, n, raiz);
    if (!m->corpo) m->corpo = raiz;
}

static void ler_html_em(motor_t *m, const char *h, int n, no_m *raiz)
{
    no_m *pilha[256]; int np = 0;
    pilha[np++] = raiz;
#define ATUAL pilha[np - 1]
    for (int i = 0; i < n;) {
        if (h[i] != '<') {
            int k = i;
            while (k < n && h[k] != '<') k++;
            /* texto */
            bool so_esp = true;
            for (int q = i; q < k; q++) if (!eh_esp(h[q])) { so_esp = false; break; }
            if (!so_esp || igual(ATUAL->tag, "pre") || igual(ATUAL->tag, "textarea")) {
                no_m *t = novo_no(m, ATUAL);
                if (!t) return;
                t->texto = 1;
                t->t = m_dup(m, h + i, k - i);
                t->nt = entidades(t->t, k - i);
                t->t[t->nt] = 0;
            } else if (ATUAL->ult && !ATUAL->ult->texto) {
                /* espaço entre elementos inline importa: guarda um espaço */
                no_m *t = novo_no(m, ATUAL);
                if (!t) return;
                t->texto = 1; t->t = (char *)" "; t->nt = 1;
            }
            i = k;
            continue;
        }
        if (i + 3 < n && h[i + 1] == '!' && h[i + 2] == '-' && h[i + 3] == '-') {
            int k = i + 4;
            while (k + 2 < n && !(h[k] == '-' && h[k + 1] == '-' && h[k + 2] == '>')) k++;
            i = k + 3;
            continue;
        }
        int k = i + 1;
        bool fecha = k < n && h[k] == '/';
        if (fecha) k++;
        if (k >= n || !(eh_letra(h[k]) || h[k] == '!' || h[k] == '?')) {
            no_m *t = novo_no(m, ATUAL);
            if (!t) return;
            t->texto = 1; t->t = (char *)"<"; t->nt = 1;
            i++;
            continue;
        }
        if (h[k] == '!' || h[k] == '?') {   /* doctype, <?xml */
            while (k < n && h[k] != '>') k++;
            i = k + 1;
            continue;
        }
        char nome[12]; int nn = 0;
        while (k < n && (eh_letra(h[k]) || eh_dig(h[k]) || h[k] == '-' || h[k] == ':')) { if (nn < 11) nome[nn++] = minusc(h[k]); k++; }
        nome[nn] = 0;
        /* atributos */
        atr_t *atrs = NULL, **fim_a = &atrs;
        bool auto_fecha = false;
        while (k < n && h[k] != '>') {
            while (k < n && (eh_esp(h[k]) || h[k] == '/')) { if (h[k] == '/') auto_fecha = true; k++; }
            if (k >= n || h[k] == '>') break;
            auto_fecha = false;
            int a0 = k;
            while (k < n && !eh_esp(h[k]) && h[k] != '=' && h[k] != '>' && h[k] != '/') k++;
            int a1 = k;
            while (k < n && eh_esp(h[k])) k++;
            const char *v = ""; int nv = 0;
            if (k < n && h[k] == '=') {
                k++;
                while (k < n && eh_esp(h[k])) k++;
                if (k < n && (h[k] == '"' || h[k] == '\'')) {
                    char q = h[k++]; int v0 = k;
                    while (k < n && h[k] != q) k++;
                    v = h + v0; nv = k - v0;
                    if (k < n) k++;
                } else {
                    int v0 = k;
                    while (k < n && !eh_esp(h[k]) && h[k] != '>') k++;
                    v = h + v0; nv = k - v0;
                }
            }
            if (fecha || a1 == a0) continue;
            atr_t *a = m_novo(m, sizeof(atr_t));
            if (!a) return;
            a->nome = m_dup(m, h + a0, a1 - a0);
            for (char *p = a->nome; *p; p++) *p = minusc(*p);
            a->valor = m_dup(m, v, nv);
            int nn2 = entidades(a->valor, nv); a->valor[nn2] = 0;
            *fim_a = a; fim_a = &a->prox;
        }
        i = k < n ? k + 1 : n;
        if (fecha) {
            int alvo = -1;
            for (int q = np - 1; q > 0 && q >= np - 40; q--) if (igual(pilha[q]->tag, nome)) { alvo = q; break; }
            if (alvo > 0) np = alvo;
            else if (igual(nome, "p")) { /* </p> sem <p>: parágrafo vazio */ }
            continue;
        }
        /* fechamentos implícitos */
        if (na_lista(nome, fecham_p)) for (int q = np - 1; q > 0 && q >= np - 6; q--) {
            if (igual(pilha[q]->tag, "p")) { np = q; break; }
            if (!igual(pilha[q]->tag, "span") && !igual(pilha[q]->tag, "b") && !igual(pilha[q]->tag, "i") && !igual(pilha[q]->tag, "a")) break;
        }
        if (igual(nome, "li")) for (int q = np - 1; q > 0 && q >= np - 6; q--) { if (igual(pilha[q]->tag, "li")) { np = q; break; } if (igual(pilha[q]->tag, "ul") || igual(pilha[q]->tag, "ol")) break; }
        if (igual(nome, "option")) for (int q = np - 1; q > 0 && q >= np - 3; q--) if (igual(pilha[q]->tag, "option")) { np = q; break; }
        if (igual(nome, "dt") || igual(nome, "dd")) for (int q = np - 1; q > 0 && q >= np - 6; q--) { if (igual(pilha[q]->tag, "dt") || igual(pilha[q]->tag, "dd")) { np = q; break; } if (igual(pilha[q]->tag, "dl")) break; }
        if (igual(nome, "tr")) for (int q = np - 1; q > 0 && q >= np - 6; q--) { if (igual(pilha[q]->tag, "tr")) { np = q; break; } if (igual(pilha[q]->tag, "table") || igual(pilha[q]->tag, "tbody") || igual(pilha[q]->tag, "thead")) break; }
        if (igual(nome, "td") || igual(nome, "th")) for (int q = np - 1; q > 0 && q >= np - 6; q--) { if (igual(pilha[q]->tag, "td") || igual(pilha[q]->tag, "th")) { np = q; break; } if (igual(pilha[q]->tag, "tr") || igual(pilha[q]->tag, "table")) break; }
        if (igual(nome, "html") || igual(nome, "head") || igual(nome, "body")) {
            no_m *ja = NULL;
            for (int q = 0; q < np; q++) if (igual(pilha[q]->tag, nome)) ja = pilha[q];
            if (ja) { if (!ja->atr) ja->atr = atrs; continue; }
        }
        no_m *e = novo_no(m, ATUAL);
        if (!e) return;
        copia_texto(e->tag, nome, sizeof e->tag);
        e->atr = atrs;
        e->id = atributo_m(e, "id");
        e->classe = atributo_m(e, "class");
        if (igual(nome, "body") && !lendo_fragmento) m->corpo = e;
        bool vazio = na_lista(nome, vazios) || auto_fecha;
        if (igual(nome, "script") || igual(nome, "style") || igual(nome, "textarea") || igual(nome, "title") || igual(nome, "xmp") || igual(nome, "noscript")) {
            /* texto cru até </nome> */
            int q = i;
            int ln = (int)tam_texto(nome);
            while (q + ln + 2 < n && !(h[q] == '<' && h[q + 1] == '/' && igual_n(h + q + 2, nome, ln))) q++;
            if (q + ln + 2 >= n) q = n;
            no_m *t = novo_no(m, e);
            if (!t) return;
            t->texto = 1;
            t->t = m_dup(m, h + i, q - i);
            t->nt = q - i;
            if (igual(nome, "textarea") || igual(nome, "title")) { t->nt = entidades(t->t, t->nt); t->t[t->nt] = 0; }
            while (q < n && h[q] != '>') q++;
            i = q < n ? q + 1 : n;
            continue;
        }
        if (igual(nome, "svg") || igual(nome, "math")) {   /* guarda o conteúdo cru (o SVG é desenhado depois) */
            int prof = 1, q = i, ini_svg = i;
            if (!auto_fecha)
                while (q < n && prof) {
                    if (h[q] == '<') {
                        if (q + 4 < n && h[q + 1] == '/' && igual_n(h + q + 2, nome, 3)) prof--;
                        else if (igual_n(h + q + 1, nome, 3)) prof++;
                    }
                    q++;
                }
            int fim_svg = q > ini_svg ? q - 1 : ini_svg;
            while (q < n && h[q - 1] != '>') q++;
            if (igual(nome, "svg") && !auto_fecha && fim_svg > ini_svg) { e->t = m_dup(m, h + ini_svg, fim_svg - ini_svg); e->nt = fim_svg - ini_svg; }
            i = q;
            continue;
        }
        if (!vazio && np < 255) pilha[np++] = e;
    }
#undef ATUAL
}

/* ================================================================ valores CSS */

enum {
    PR_NADA, PR_DISPLAY, PR_POSITION, PR_FLOAT, PR_CLEAR, PR_WIDTH, PR_HEIGHT, PR_MINW, PR_MAXW, PR_MINH, PR_MAXH,
    PR_MARGIN, PR_MT, PR_MR, PR_MB, PR_ML, PR_PADDING, PR_PT, PR_PR, PR_PB, PR_PL,
    PR_BORDER, PR_BT, PR_BR, PR_BB, PR_BL, PR_BWIDTH, PR_BCOLOR, PR_BSTYLE, PR_RADIUS,
    PR_COLOR, PR_BG, PR_BGCOLOR, PR_FONT, PR_FSIZE, PR_FWEIGHT, PR_FSTYLE, PR_TALIGN, PR_TDECO, PR_LHEIGHT,
    PR_WSPACE, PR_LIST, PR_LISTTYPE, PR_VISIBILITY, PR_OVERFLOW, PR_BOXSIZING,
    PR_FLEX, PR_FDIR, PR_FWRAP, PR_FFLOW, PR_JUSTIFY, PR_AITEMS, PR_ASELF, PR_GROW, PR_SHRINK, PR_BASIS, PR_GAP, PR_RGAP, PR_CGAP, PR_ORDER,
    PR_GTC, PR_GCOL, PR_GCS, PR_GCE, PR_GROW_L, PR_TOP, PR_RIGHT, PR_BOTTOM, PR_LEFT, PR_INSET, PR_TTRANSFORM, PR_VALIGN, PR_ZINDEX,
    PR_ACONTENT, PR_PITEMS, PR_OVX, PR_OVY, PR_BTW, PR_BRW, PR_BBW, PR_BLW, PR_BTC, PR_BRC, PR_BBC, PR_BLC, PR_PCONTENT, PR_TDLINE,
    PR_GTA, PR_GAREA, PR_OPACITY, PR_MINLINE, PR_MBLOCK, PR_PINLINE, PR_PBLOCK, PR_BGIMAGE, PR_BGSIZE, PR_MASK, PR_CONTENT, PR_TRANSFORM, PR_FFAMILY,
    PR_BGPOS, PR_BGREP, PR_BGPOSX, PR_BGPOSY, PR_FSTRETCH, PR_FVS, PR_LSPACING, PR_FILL, PR_STROKE, PR_SWIDTH, PR_BSPACING, PR_BCOLLAPSE,
    PR_FILTER, PR_ANIM, PR_ANIMNAME, PR_ANIMDUR, PR_ANIMITER, PR_ANIMDELAY, PR_ANIMFILL,
    PR_TRANS, PR_TRANSPROP, PR_TRANSDUR, PR_TRANSDELAY, PR_TRANSEASE,
    /* D271 */
    PR_BSHADOW, PR_OUTLINE, PR_OUTW, PR_OUTC, PR_OUTS, PR_OUTO, PR_TSHADOW, PR_OFIT, PR_OPOS, PR_ARATIO, PR_TINDENT, PR_WSPACING,
    PR_OWRAP, PR_WWRAP, PR_WBREAK, PR_TDCOLOR, PR_GTR, PR_GAF, PR_GAR, PR_JITEMS, PR_JSELF, PR_GRE, PR_PSELF,
    PR_TLAYOUT,
    PR_CUSTOM, PR_QTD
};
static const char *const nomes_prop[] = {
    "", "display", "position", "float", "clear", "width", "height", "min-width", "max-width", "min-height", "max-height",
    "margin", "margin-top", "margin-right", "margin-bottom", "margin-left", "padding", "padding-top", "padding-right", "padding-bottom", "padding-left",
    "border", "border-top", "border-right", "border-bottom", "border-left", "border-width", "border-color", "border-style", "border-radius",
    "color", "background", "background-color", "font", "font-size", "font-weight", "font-style", "text-align", "text-decoration", "line-height",
    "white-space", "list-style", "list-style-type", "visibility", "overflow", "box-sizing",
    "flex", "flex-direction", "flex-wrap", "flex-flow", "justify-content", "align-items", "align-self", "flex-grow", "flex-shrink", "flex-basis", "gap", "row-gap", "column-gap", "order",
    "grid-template-columns", "grid-column", "grid-column-start", "grid-column-end", "grid-row", "top", "right", "bottom", "left", "inset", "text-transform", "vertical-align", "z-index",
    "align-content", "place-items", "overflow-x", "overflow-y", "border-top-width", "border-right-width", "border-bottom-width", "border-left-width",
    "border-top-color", "border-right-color", "border-bottom-color", "border-left-color", "place-content", "text-decoration-line",
    "grid-template-areas", "grid-area", "opacity", "-margin-inline", "-margin-block", "-padding-inline", "-padding-block", "background-image", "background-size", "mask-image", "content", "transform", "font-family",
    "background-position", "background-repeat", "background-position-x", "background-position-y", "font-stretch", "font-variation-settings", "letter-spacing", "fill", "stroke", "stroke-width", "border-spacing", "border-collapse",
    "filter", "animation", "animation-name", "animation-duration", "animation-iteration-count", "animation-delay", "animation-fill-mode",
    "transition", "transition-property", "transition-duration", "transition-delay", "transition-timing-function",
    "box-shadow", "outline", "outline-width", "outline-color", "outline-style", "outline-offset", "text-shadow", "object-fit", "object-position", "aspect-ratio", "text-indent", "word-spacing",
    "overflow-wrap", "word-wrap", "word-break", "text-decoration-color", "grid-template-rows", "grid-auto-flow", "grid-auto-rows", "justify-items", "justify-self", "grid-row-end", "place-self",
    "table-layout",
};

static int achar_prop(const char *p, int n)
{
    if (n > 2 && p[0] == '-' && p[1] == '-') return PR_CUSTOM;
    if (n > 8 && igual_n(p, "-webkit-", 8)) { p += 8; n -= 8; }
    static const struct { const char *n; int p; } logicas[] = {
        {"margin-inline-start", PR_ML}, {"margin-inline-end", PR_MR}, {"margin-block-start", PR_MT}, {"margin-block-end", PR_MB},
        {"padding-inline-start", PR_PL}, {"padding-inline-end", PR_PR}, {"padding-block-start", PR_PT}, {"padding-block-end", PR_PB},
        {"margin-inline", PR_MINLINE}, {"margin-block", PR_MBLOCK}, {"padding-inline", PR_PINLINE}, {"padding-block", PR_PBLOCK},
        {"inset-inline-start", PR_LEFT}, {"inset-inline-end", PR_RIGHT}, {"inset-block-start", PR_TOP}, {"inset-block-end", PR_BOTTOM},
        {"inline-size", PR_WIDTH}, {"block-size", PR_HEIGHT}, {"max-inline-size", PR_MAXW}, {"min-inline-size", PR_MINW},
        {"max-block-size", PR_MAXH}, {"min-block-size", PR_MINH}, {"grid-row-start", PR_GROW_L}, {"mask", PR_MASK},
    };
    for (unsigned i = 0; i < sizeof logicas / sizeof logicas[0]; i++) if ((int)tam_texto(logicas[i].n) == n && igual_n(p, logicas[i].n, n)) return logicas[i].p;
    for (int i = 1; i < PR_CUSTOM; i++) if ((int)tam_texto(nomes_prop[i]) == n && igual_n(p, nomes_prop[i], n)) return i;
    if (n == 10 && igual_n(p, "grid-gap", 8)) return PR_GAP;
    return PR_NADA;
}

/* Lê um número decimal: devolve x100. */
static int num100(const char *s, int n, int *usado)
{
    int i = 0, neg = 0, v = 0, frac = 0, dig = 0;
    if (i < n && (s[i] == '-' || s[i] == '+')) { neg = s[i] == '-'; i++; }
    while (i < n && eh_dig(s[i])) { if (v < 10000000) v = v * 10 + (s[i] - '0'); i++; dig++; }
    v *= 100;
    if (i < n && s[i] == '.') {
        i++;
        int m = 10;
        while (i < n && eh_dig(s[i])) { if (m) { frac += (s[i] - '0') * m; m /= 10; } i++; dig++; }
    }
    if (!dig) { *usado = 0; return 0; }
    v += frac;
    if (i + 1 < n && (s[i] | 32) == 'e' && (eh_dig(s[i + 1]) || (i + 2 < n && (s[i + 1] == '-' || s[i + 1] == '+') && eh_dig(s[i + 2])))) {
        int j = i + 1, en = 0, ex = 0;      /* 4e1, 2.5e-1 (o «e» de «em» não leva algarismo atrás) */
        if (s[j] == '-' || s[j] == '+') { en = s[j] == '-'; j++; }
        while (j < n && eh_dig(s[j])) { if (ex < 100) ex = ex * 10 + (s[j] - '0'); j++; }
        for (; ex > 0; ex--) { if (en) v /= 10; else if (v < 100000000) v *= 10; }
        i = j;
    }
    *usado = i;
    return neg ? -v : v;
}

/* O contexto das contas de calc(): o tamanho da fonte do elemento, o da raiz (rem)
 * e a janela. A cascata põe-nos antes de ler cada declaração. */
/* Zoom de la página (D489): todo lo que el CSS da en unidades absolutas (px, pt, in, cm, mm, pc, Q),
 * el tamaño de letra inicial, los bordes y las imágenes se multiplican por zoom_pct/100 al leerlos,
 * de modo que el texto se vuelve a maquetar a su tamaño real (no se estira un mapa de bits). */
static int zoom_pct = 100;
#define ZPX(v) ((int)(((int64_t)(v) * zoom_pct + (zoom_pct >= 100 ? 50 : 0)) / 100))
#define ZBASE (16 * zoom_pct / 100)
static int cc_tam = 16, rem_px = 16, cc_vw = 1024, cc_vh = 768, cc_ch = 50;

/* Um valor de calc(): px (em 1/64) mais uma percentagem (x100); «num» é um número
 * sem unidade (para multiplicar e dividir). */
typedef struct { int32_t px64, pct; uint8_t num, erro; } conta_t;
static conta_t conta_soma(const char *s, int n, int *i, int prof);

static int32_t conta_ref(const conta_t *c) { return c->px64 + (int32_t)((int64_t)c->pct * cc_vw * 64 / 10000); }   /* para comparar em min()/max() */

static conta_t conta_fator(const char *s, int n, int *i, int prof)
{
    conta_t r = { 0, 0, 0, 0 };
    while (*i < n && eh_esp(s[*i])) (*i)++;
    if (*i >= n || prof > 8) { r.erro = 1; return r; }
    if (s[*i] == '-' && *i + 1 < n && (s[*i + 1] == '(' || eh_letra(s[*i + 1]))) { (*i)++; r = conta_fator(s, n, i, prof + 1); r.px64 = -r.px64; r.pct = -r.pct; return r; }
    int fn = 0;     /* 1 parênteses ou calc(), 2 min(), 3 max(), 4 clamp() */
    if (s[*i] == '(') { fn = 1; (*i)++; }
    else if (n - *i > 5 && igual_n(s + *i, "calc(", 5)) { fn = 1; *i += 5; }
    else if (n - *i > 4 && igual_n(s + *i, "min(", 4)) { fn = 2; *i += 4; }
    else if (n - *i > 4 && igual_n(s + *i, "max(", 4)) { fn = 3; *i += 4; }
    else if (n - *i > 6 && igual_n(s + *i, "clamp(", 6)) { fn = 4; *i += 6; }
    if (fn) {
        conta_t a[8]; int k = 0;
        for (;;) {
            conta_t x = conta_soma(s, n, i, prof + 1);
            if (x.erro) { r.erro = 1; return r; }
            if (k < 8) a[k++] = x;
            while (*i < n && eh_esp(s[*i])) (*i)++;
            if (*i < n && s[*i] == ',' && fn > 1) { (*i)++; continue; }
            break;
        }
        if (*i < n && s[*i] == ')') (*i)++;
        if (fn == 4 && k == 3) {     /* clamp(mín, ideal, máx) = max(mín, min(ideal, máx)) */
            r = conta_ref(&a[1]) > conta_ref(&a[2]) ? a[2] : a[1];
            if (conta_ref(&a[0]) > conta_ref(&r)) r = a[0];
            return r;
        }
        r = a[0];
        for (int q = 1; q < k; q++) if (fn == 2 ? conta_ref(&a[q]) < conta_ref(&r) : fn == 3 ? conta_ref(&a[q]) > conta_ref(&r) : 0) r = a[q];
        return r;
    }
    int u; int v = num100(s + *i, n - *i, &u);
    if (!u) { r.erro = 1; return r; }
    *i += u;
    const char *un = s + *i; int nu = 0;
    while (*i + nu < n && (eh_letra(un[nu]) || un[nu] == '%')) nu++;
    *i += nu;
    int64_t x = (int64_t)v * 64;    /* o valor x100 em 1/64 */
    int64_t xz = x * zoom_pct / 100;   /* o mesmo com o zoom, para as unidades absolutas */
    if (nu == 0) { r.num = 1; r.px64 = (int32_t)(x / 100); }
    else if (nu == 1 && un[0] == '%') r.pct = v;
    else if (nu == 2 && igual_n(un, "px", 2)) r.px64 = (int32_t)(xz / 100);
    else if (nu == 2 && igual_n(un, "em", 2)) r.px64 = (int32_t)(x * cc_tam / 100);
    else if (nu == 3 && igual_n(un, "rem", 3)) r.px64 = (int32_t)(x * rem_px / 100);
    else if (nu == 2 && igual_n(un, "ch", 2)) r.px64 = (int32_t)(x * cc_tam * cc_ch / 10000);
    else if (nu == 2 && igual_n(un, "ex", 2)) r.px64 = (int32_t)(x * cc_tam / 200);
    else if (nu == 2 && igual_n(un, "vw", 2)) r.px64 = (int32_t)(x * cc_vw / 10000);
    else if (nu >= 2 && nu <= 3 && (un[nu - 2] | 32) == 'v' && (un[nu - 1] | 32) == 'h') r.px64 = (int32_t)(x * cc_vh / 10000);
    else if (nu == 4 && igual_n(un, "vmin", 4)) r.px64 = (int32_t)(x * (cc_vw < cc_vh ? cc_vw : cc_vh) / 10000);
    else if (nu == 4 && igual_n(un, "vmax", 4)) r.px64 = (int32_t)(x * (cc_vw > cc_vh ? cc_vw : cc_vh) / 10000);
    else if (nu == 2 && igual_n(un, "pt", 2)) r.px64 = (int32_t)(xz * 4 / 300);
    else if (nu == 2 && igual_n(un, "pc", 2)) r.px64 = (int32_t)(xz * 16 / 100);
    else if (nu == 2 && igual_n(un, "in", 2)) r.px64 = (int32_t)(xz * 96 / 100);
    else if (nu == 2 && igual_n(un, "cm", 2)) r.px64 = (int32_t)(xz * 9600 / 25400);
    else if (nu == 2 && igual_n(un, "mm", 2)) r.px64 = (int32_t)(xz * 960 / 25400);
    else r.erro = 1;
    return r;
}

static conta_t conta_produto(const char *s, int n, int *i, int prof)
{
    conta_t r = conta_fator(s, n, i, prof);
    while (!r.erro) {
        while (*i < n && eh_esp(s[*i])) (*i)++;
        if (*i >= n || (s[*i] != '*' && s[*i] != '/')) break;
        char op = s[(*i)++];
        conta_t b = conta_fator(s, n, i, prof);
        if (b.erro) { r.erro = 1; break; }
        if (op == '*') {
            if (!b.num) { conta_t z = r; r = b; b = z; }     /* número * medida */
            if (!b.num) { r.erro = 1; break; }
            r.px64 = (int32_t)((int64_t)r.px64 * b.px64 / 64); r.pct = (int32_t)((int64_t)r.pct * b.px64 / 64);
        } else {
            if (!b.num || !b.px64) { r.erro = 1; break; }
            r.px64 = (int32_t)((int64_t)r.px64 * 64 / b.px64); r.pct = (int32_t)((int64_t)r.pct * 64 / b.px64);
        }
    }
    return r;
}

static conta_t conta_soma(const char *s, int n, int *i, int prof)
{
    conta_t r = conta_produto(s, n, i, prof);
    while (!r.erro) {
        while (*i < n && eh_esp(s[*i])) (*i)++;
        if (*i >= n || (s[*i] != '+' && s[*i] != '-')) break;
        char op = s[(*i)++];
        conta_t b = conta_produto(s, n, i, prof);
        if (b.erro) { r.erro = 1; break; }
        if (op == '+') { r.px64 += b.px64; r.pct += b.pct; } else { r.px64 -= b.px64; r.pct -= b.pct; }
        r.num = r.num && b.num;
    }
    return r;
}

static bool ler_medida_m(const char *s, int n, medida_t *m)
{
    while (n && eh_esp(*s)) { s++; n--; }
    while (n && eh_esp(s[n - 1])) n--;
    if (!n) return false;
    if (n == 4 && igual_n(s, "auto", 4)) { m->u = U_AUTO; m->v = 0; return true; }
    if (n == 4 && igual_n(s, "none", 4)) { m->u = U_NONE; m->v = 0; return true; }
    if (n >= 11 && igual_n(s, "max-content", 11)) { m->u = U_MAXC; return true; }
    if (n >= 11 && igual_n(s, "min-content", 11)) { m->u = U_MINC; return true; }
    if (n >= 11 && igual_n(s, "fit-content", 11)) { m->u = U_FIT; return true; }
    if ((n > 5 && igual_n(s, "calc(", 5)) || (n > 4 && (igual_n(s, "min(", 4) || igual_n(s, "max(", 4))) || (n > 6 && igual_n(s, "clamp(", 6))) {
        int i = 0;
        conta_t c = conta_soma(s, n, &i, 0);
        if (c.erro) return false;
        int px = (c.px64 + (c.px64 >= 0 ? 32 : -32)) / 64;
        if (!c.pct) { m->u = U_PX; m->v = px; }
        else if (!px) { m->u = U_PCT; m->v = c.pct; }
        else {
            int d = c.pct / 10;
            if (d > 32767) d = 32767; else if (d < -32768) d = -32768;
            if (px > 32767) px = 32767; else if (px < -32768) px = -32768;
            m->u = U_CALC; m->v = (int32_t)(((uint32_t)d << 16) | ((uint32_t)px & 0xFFFF));
        }
        return true;
    }
    int u; int v = num100(s, n, &u);
    if (!u) return false;
    const char *un = s + u; int nu = n - u;
    if (nu == 0) { m->u = v == 0 ? U_PX : U_PX; m->v = v / 100; return true; }
    if (nu == 2 && igual_n(un, "px", 2)) { m->u = U_PX; m->v = zoom_pct == 100 ? v / 100 : (int)((int64_t)v * zoom_pct / 10000); return true; }
    if (nu == 1 && un[0] == '%') { m->u = U_PCT; m->v = v; return true; }
    if (nu == 2 && igual_n(un, "em", 2)) { m->u = U_EM; m->v = v; return true; }
    if (nu == 3 && igual_n(un, "rem", 3)) { m->u = U_REM; m->v = v; return true; }
    if (nu == 2 && igual_n(un, "vw", 2)) { m->u = U_VW; m->v = v; return true; }
    if (nu == 2 && igual_n(un, "vh", 2)) { m->u = U_VH; m->v = v; return true; }
    if (nu == 4 && igual_n(un, "dvh", 3)) { m->u = U_VH; m->v = v; return true; }
    if (nu == 3 && (igual_n(un, "dvh", 3) || igual_n(un, "svh", 3) || igual_n(un, "lvh", 3))) { m->u = U_VH; m->v = v; return true; }
    if (nu == 2 && igual_n(un, "pt", 2)) { m->u = U_PX; m->v = (int)((int64_t)v * 4 * zoom_pct / 30000); return true; }
    if (nu == 2 && igual_n(un, "fr", 2)) { m->u = U_FR; m->v = v; return true; }
    if (nu == 2 && igual_n(un, "ch", 2)) { m->u = U_EM; m->v = v * cc_ch / 100; return true; }
    if (nu == 2 && igual_n(un, "ex", 2)) { m->u = U_EM; m->v = v / 2; return true; }
    if (nu == 4 && (igual_n(un, "vmin", 4) || igual_n(un, "vmax", 4))) { m->u = (cc_vw < cc_vh) == ((un[2] | 32) == 'i') ? U_VW : U_VH; m->v = v; return true; }
    if (nu == 2 && igual_n(un, "in", 2)) { m->u = U_PX; m->v = (int)(((int64_t)v * 96 * zoom_pct + 5000) / 10000); return true; }
    if (nu == 2 && igual_n(un, "cm", 2)) { m->u = U_PX; m->v = (int)(((int64_t)v * 9600 * zoom_pct + 1270000) / 2540000); return true; }
    if (nu == 2 && igual_n(un, "mm", 2)) { m->u = U_PX; m->v = (int)(((int64_t)v * 960 * zoom_pct + 1270000) / 2540000); return true; }
    if (nu == 2 && igual_n(un, "pc", 2)) { m->u = U_PX; m->v = (int)((int64_t)v * 16 * zoom_pct / 10000); return true; }
    if (nu == 1 && (un[0] | 32) == 'q') { m->u = U_PX; m->v = (int)((int64_t)v * 96 * zoom_pct / 1016000); return true; }
    return false;
}

static const struct { const char *n; uint32_t c; } cores_nome[] = {
    {"black",0x000000},{"white",0xFFFFFF},{"red",0xFF0000},{"green",0x008000},{"blue",0x0000FF},{"gray",0x808080},{"grey",0x808080},
    {"silver",0xC0C0C0},{"yellow",0xFFFF00},{"orange",0xFFA500},{"purple",0x800080},{"navy",0x000080},{"teal",0x008080},
    {"maroon",0x800000},{"olive",0x808000},{"lime",0x00FF00},{"aqua",0x00FFFF},{"cyan",0x00FFFF},{"fuchsia",0xFF00FF},
    {"magenta",0xFF00FF},{"pink",0xFFC0CB},{"brown",0xA52A2A},{"lightgray",0xD3D3D3},{"lightgrey",0xD3D3D3},{"darkgray",0xA9A9A9},
    {"darkgrey",0xA9A9A9},{"whitesmoke",0xF5F5F5},{"gainsboro",0xDCDCDC},{"dimgray",0x696969},{"darkblue",0x00008B},
    {"darkgreen",0x006400},{"darkred",0x8B0000},{"gold",0xFFD681},{"beige",0xF5F5DC},{"ivory",0xFFFFF0},{"lightblue",0xADD8E6},
    {"skyblue",0x87CEEB},{"steelblue",0x4682B4},{"royalblue",0x4169E1},{"dodgerblue",0x1E90FF},{"crimson",0xDC143C},{"tomato",0xFF6347},
    {"coral",0xFF7F50},{"salmon",0xFA8072},{"khaki",0xF0E68C},{"indigo",0x4B0082},{"violet",0xEE82EE},{"tan",0xD2B48C},
    {"lightyellow",0xFFFFE0},{"lightgreen",0x90EE90},{"aliceblue",0xF0F8FF},{"ghostwhite",0xF8F8FF},{"snow",0xFFFAFA},
    {"linen",0xFAF0E6},{"seagreen",0x2E8B57},{"slategray",0x708090},{"darkslategray",0x2F4F4F},{"midnightblue",0x191970},
    {"forestgreen",0x228B22},{"firebrick",0xB22222},{"chocolate",0xD2691E},{"orangered",0xFF4500},{"hotpink",0xFF69B4},
    {"lightcoral",0xF08080},{"honeydew",0xF0FFF0},{"mintcream",0xF5FFFA},{"lavender",0xE6E6FA},{"wheat",0xF5DEB3},
};

/* ---- oklab / oklch y color-mix (D489): aritmética en coma flotante con la x87 ---- */
static double f_sqrt(double x) { double r; __asm__("fsqrt" : "=t"(r) : "0"(x)); return r; }
static double f_sin(double x) { double r; __asm__("fsin" : "=t"(r) : "0"(x)); return r; }
static double f_cos(double x) { double r; __asm__("fcos" : "=t"(r) : "0"(x)); return r; }
static double f_cbrt(double x)
{
    if (x <= 0) return 0;
    double y = x > 1 ? x / 3 : 1;
    for (int i = 0; i < 40; i++) y = (2 * y + x / (y * y)) / 3;
    return y;
}
/* lineal -> sRGB de 8 bits: 1.055 * x^(5/12) - 0.055, con x^(5/12) = cbrt(x) * x^(1/12) */
static int gama_srgb(double lin)
{
    if (lin <= 0) return 0;
    if (lin >= 1) return 255;
    double v = lin <= 0.0031308 ? 12.92 * lin : 1.055 * (f_cbrt(lin) * f_sqrt(f_sqrt(f_cbrt(lin)))) - 0.055;
    int r = (int)(v * 255 + 0.5);
    return r < 0 ? 0 : r > 255 ? 255 : r;
}
static uint32_t oklab_rgb(double L, double a, double b)
{
    double l_ = L + 0.3963377774 * a + 0.2158037573 * b, m_ = L - 0.1055613458 * a - 0.0638541728 * b, s_ = L - 0.0894841775 * a - 1.2914855480 * b;
    double l = l_ * l_ * l_, m = m_ * m_ * m_, s2 = s_ * s_ * s_;
    double r = 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s2;
    double g = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s2;
    double bl = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s2;
    return ((uint32_t)gama_srgb(r) << 16) | ((uint32_t)gama_srgb(g) << 8) | (uint32_t)gama_srgb(bl);
}
/* un número decimal (con %, deg...) a double; *usado = bytes leídos (0 = no es un número); *pct = llevaba % */
static double num_f(const char *s, int n, int *usado, bool *pct)
{
    int i = 0; double v = 0, sg = 1;
    *pct = false;
    if (i < n && (s[i] == '-' || s[i] == '+')) { if (s[i] == '-') sg = -1; i++; }
    int dig = 0;
    while (i < n && eh_dig(s[i])) { v = v * 10 + (s[i] - '0'); i++; dig++; }
    if (i < n && s[i] == '.') { i++; double f = 0.1; while (i < n && eh_dig(s[i])) { v += (s[i] - '0') * f; f /= 10; i++; dig++; } }
    if (!dig) { *usado = 0; return 0; }
    if (i < n && s[i] == '%') { *pct = true; i++; }
    else while (i < n && eh_letra(s[i])) i++;      /* deg, rad no se distinguen: grados */
    *usado = i;
    return sg * v;
}
static bool ler_cor(const char *s, int n, uint32_t *c, uint32_t atual);
/* oklch(L C H [/ A]) y oklab(L a b [/ A]) */
static bool cor_ok(const char *s, int n, bool lch, uint32_t *c)
{
    int i = lch ? 6 : 6;
    if (n < 8) return false;
    double v[4] = { 0, 0, 0, 1 }; int k = 0;
    bool pc[4] = { false, false, false, false };
    while (i < n && k < 4) {
        while (i < n && (eh_esp(s[i]) || s[i] == ',' || s[i] == '/')) i++;
        if (i < n && s[i] == ')') break;
        int u; bool p;
        double x = num_f(s + i, n - i, &u, &p);
        if (!u) { if (n - i >= 4 && igual_n(s + i, "none", 4)) { i += 4; k++; continue; } return false; }
        i += u; v[k] = x; pc[k] = p; k++;
    }
    if (k < 3) return false;
    double L = pc[0] ? v[0] / 100 : v[0];
    double A = k > 3 ? (pc[3] ? v[3] / 100 : v[3]) : 1;
    if (A < 0) A = 0;
    if (A > 1) A = 1;
    double a, b;
    if (lch) { double C = pc[1] ? v[1] * 0.4 / 100 : v[1], h = v[2] * 3.14159265358979 / 180; a = C * f_cos(h); b = C * f_sin(h); }
    else { a = pc[1] ? v[1] * 0.4 / 100 : v[1]; b = pc[2] ? v[2] * 0.4 / 100 : v[2]; }
    *c = ((uint32_t)(A * 255 + 0.5) << 24) | oklab_rgb(L, a, b);
    return true;
}
/* color-mix(in srgb, color [p%], color [p%]): se mezcla en sRGB sea cual sea el espacio pedido */
static bool cor_mix(const char *s, int n, uint32_t *c, uint32_t atual)
{
    int i = 10, f = n;
    if (f > i && s[f - 1] == ')') f--;
    int ini[3], fim[3], k = 0, prof = 0, a0 = i;
    for (int q = i; q <= f && k < 3; q++) {
        if (q < f && s[q] == '(') prof++;
        else if (q < f && s[q] == ')') prof--;
        if (q == f || (s[q] == ',' && !prof)) { ini[k] = a0; fim[k] = q; k++; a0 = q + 1; }
    }
    if (k < 3) return false;       /* "in srgb", color, color */
    uint32_t col[2]; double pct[2] = { -1, -1 };
    for (int q = 0; q < 2; q++) {
        const char *t = s + ini[q + 1]; int nt = fim[q + 1] - ini[q + 1];
        while (nt && eh_esp(*t)) { t++; nt--; }
        while (nt && eh_esp(t[nt - 1])) nt--;
        /* porcentaje al final o al principio */
        int u; bool p;
        int z = nt; while (z > 0 && !eh_esp(t[z - 1]) && t[z - 1] != ')') z--;
        if (z > 0 && z < nt && t[nt - 1] == '%') { double x = num_f(t + z, nt - z, &u, &p); if (u && p) { pct[q] = x; nt = z; while (nt && eh_esp(t[nt - 1])) nt--; } }
        else { double x = num_f(t, nt, &u, &p); if (u && p) { pct[q] = x; t += u; nt -= u; while (nt && eh_esp(*t)) { t++; nt--; } } }
        if (!ler_cor(t, nt, &col[q], atual)) return false;
    }
    if (pct[0] < 0 && pct[1] < 0) pct[0] = pct[1] = 50;
    else if (pct[0] < 0) pct[0] = 100 - pct[1];
    else if (pct[1] < 0) pct[1] = 100 - pct[0];
    double tot = pct[0] + pct[1];
    if (tot <= 0) return false;
    double w0 = pct[0] / tot, w1 = pct[1] / tot, alfa = tot >= 100 ? 1 : tot / 100;
    uint32_t r = 0;
    for (int sh = 0; sh <= 24; sh += 8) {
        double x = ((col[0] >> sh) & 255) * w0 + ((col[1] >> sh) & 255) * w1;
        if (sh == 24) x *= alfa;
        r |= (uint32_t)(x + 0.5) << sh;
    }
    *c = r;
    return true;
}

/* Cor: devolve true e *c = 0xAARRGGBB (AA = 0 transparente). */
static bool ler_cor(const char *s, int n, uint32_t *c, uint32_t atual)
{
    while (n && eh_esp(*s)) { s++; n--; }
    while (n && eh_esp(s[n - 1])) n--;
    if (!n) return false;
    if (s[0] == '#') {
        uint32_t v = 0; int d = 0;
        for (int i = 1; i < n; i++) {
            char h = (char)(s[i] | 32);
            int x = eh_dig(s[i]) ? s[i] - '0' : (h >= 'a' && h <= 'f') ? h - 'a' + 10 : -1;
            if (x < 0) return false;
            v = v * 16 + (uint32_t)x; d++;
        }
        if (d == 3 || d == 4) {
            uint32_t r = (v >> (d == 4 ? 12 : 8)) & 15, g = (v >> (d == 4 ? 8 : 4)) & 15, b = (v >> (d == 4 ? 4 : 0)) & 15;
            uint32_t a = d == 4 ? (v & 15) * 17 : 255;
            *c = (a << 24) | (r * 17 << 16) | (g * 17 << 8) | (b * 17);
            return true;
        }
        if (d == 6) { *c = 0xFF000000u | v; return true; }
        if (d == 8) { *c = ((v & 255) << 24) | (v >> 8); return true; }
        return false;
    }
    if ((n > 4 && igual_n(s, "rgb(", 4)) || (n > 5 && igual_n(s, "rgba(", 5))) {
        int i = s[3] == 'a' ? 5 : 4, comp[4] = { 0, 0, 0, 100 }, k = 0;
        while (i < n && k < 4) {
            while (i < n && (eh_esp(s[i]) || s[i] == ',' || s[i] == '/')) i++;
            int u; int v = num100(s + i, n - i, &u);
            if (!u) break;
            i += u;
            if (i < n && s[i] == '%') { v = k < 3 ? v * 255 / 10000 * 100 : v / 100; i++; }
            if (k < 3) comp[k] = v / 100; else comp[k] = v;
            k++;
        }
        if (k < 3) return false;
        int a = k == 4 ? comp[3] : 100;
        if (a > 100) a = 100;
        if (a < 0) a = 0;
        uint32_t A = (uint32_t)(a * 255 / 100);
        for (int q = 0; q < 3; q++) comp[q] = comp[q] < 0 ? 0 : comp[q] > 255 ? 255 : comp[q];
        *c = (A << 24) | ((uint32_t)comp[0] << 16) | ((uint32_t)comp[1] << 8) | (uint32_t)comp[2];
        return true;
    }
    if ((n > 4 && igual_n(s, "hsl(", 4)) || (n > 5 && igual_n(s, "hsla(", 5))) {
        int i = s[3] == 'a' ? 5 : 4, comp[4] = { 0, 0, 0, 100 }, k = 0;
        while (i < n && k < 4) {
            while (i < n && (eh_esp(s[i]) || s[i] == ',' || s[i] == '/')) i++;
            int u; int v = num100(s + i, n - i, &u);
            if (!u) break;
            i += u;
            while (i < n && eh_letra(s[i])) i++;
            if (i < n && s[i] == '%') i++;
            comp[k++] = v / 100;
        }
        if (k < 3) return false;
        int h = ((comp[0] % 360) + 360) % 360, sat = comp[1], l = comp[2];
        int cc = (100 - (2 * l - 100 < 0 ? 100 - 2 * l : 2 * l - 100)) * sat / 100;   /* croma x100 */
        int hp = h * 100 / 60, x = cc * (100 - (hp % 200 - 100 < 0 ? 100 - hp % 200 : hp % 200 - 100)) / 100;
        int r = 0, g = 0, b = 0;
        if (hp < 100) { r = cc; g = x; } else if (hp < 200) { r = x; g = cc; } else if (hp < 300) { g = cc; b = x; }
        else if (hp < 400) { g = x; b = cc; } else if (hp < 500) { r = x; b = cc; } else { r = cc; b = x; }
        int mm = l - cc / 2;
        r = (r + mm) * 255 / 100; g = (g + mm) * 255 / 100; b = (b + mm) * 255 / 100;
        r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
        int a = k == 4 ? (comp[3] <= 1 ? comp[3] * 100 : comp[3]) : 100;
        *c = ((uint32_t)(a * 255 / 100) << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        return true;
    }
    if (n > 6 && igual_n(s, "oklch(", 6)) return cor_ok(s, n, true, c);
    if (n > 6 && igual_n(s, "oklab(", 6)) return cor_ok(s, n, false, c);
    if (n > 10 && igual_n(s, "color-mix(", 10)) return cor_mix(s, n, c, atual);
    if (n > 11 && igual_n(s, "light-dark(", 11)) {      /* se escoge la de tema claro, la primera */
        int prof = 0, q = 11;
        while (q < n && (prof || s[q] != ',')) { if (s[q] == '(') prof++; else if (s[q] == ')') prof--; q++; }
        return ler_cor(s + 11, q - 11, c, atual);
    }
    if (n == 11 && igual_n(s, "transparent", 11)) { *c = 0; return true; }
    if (n == 12 && igual_n(s, "currentcolor", 12)) { *c = atual | 0xFF000000u; return true; }
    for (unsigned i = 0; i < sizeof cores_nome / sizeof cores_nome[0]; i++)
        if ((int)tam_texto(cores_nome[i].n) == n && igual_n(s, cores_nome[i].n, n)) { *c = 0xFF000000u | cores_nome[i].c; return true; }
    return false;
}

/* Divide valor em palavras (respeitando parênteses). */
static int palavras(const char *s, int n, const char **p, int *t, int max)
{
    int k = 0, i = 0;
    while (i < n && k < max) {
        while (i < n && (eh_esp(s[i]) || s[i] == ',')) i++;
        if (i >= n) break;
        int ini = i, prof = 0;
        while (i < n && (prof || (!eh_esp(s[i]) && s[i] != ','))) {
            if (s[i] == '(') prof++;
            else if (s[i] == ')') prof--;
            i++;
        }
        p[k] = s + ini; t[k] = i - ini; k++;
    }
    return k;
}

/* ================================================================ seletores */

static const char *pular_esp(const char *s, const char *f) { while (s < f && eh_esp(*s)) s++; return s; }

static bool ler_seletor(motor_t *m, const char *s, const char *f, seletor_t *sel);
static int sub_prof;    /* :is(:not(:has(...))): fundo da recursão */

/* A lista de seletores de :is()/:where()/:not()/:has() (até 8, separados por vírgula). */
static subsel_t *ler_subsel(motor_t *m, int tipo, const char *arg, int na, int *espec)
{
    subsel_t *ss = m_novo(m, sizeof *ss);
    if (!ss || sub_prof >= 3) return NULL;
    ss->tipo = (uint8_t)tipo;
    int cabem = 1;      /* um seletor por vírgula de fora (cada um ocupa mais de 1 KB: só os que há) */
    for (int i = 0, prof = 0; i < na; i++) { if (arg[i] == '(' || arg[i] == '[') prof++; else if (arg[i] == ')' || arg[i] == ']') prof--; else if (arg[i] == ',' && !prof) cabem++; }
    if (cabem > 8) cabem = 8;
    ss->s = m_novo(m, cabem * (int)sizeof(seletor_t));
    if (!ss->s) return NULL;
    *espec = 0;
    sub_prof++;
    const char *f = arg + na;
    for (const char *a = arg; a < f && ss->n < cabem;) {
        const char *b = a; int prof = 0;
        while (b < f && (prof || *b != ',')) { if (*b == '(' || *b == '[') prof++; else if (*b == ')' || *b == ']') prof--; b++; }
        const char *q = pular_esp(a, b);
        char comb = ' ';
        if (tipo == SUB_HAS && q < b && (*q == '>' || *q == '+' || *q == '~')) { comb = *q; q = pular_esp(q + 1, b); }
        if (ler_seletor(m, q, b, &ss->s[ss->n])) {
            if (ss->s[ss->n].espec > *espec) *espec = ss->s[ss->n].espec;
            ss->comb[ss->n] = comb;
            ss->n++;
        } else if (tipo == SUB_NOT) { sub_prof--; return NULL; }   /* :not() com algo que não se entende: a regra não vale */
        a = b + 1;
    }
    sub_prof--;
    return ss;
}

static void ler_nth(const char *arg, int na, int *pa, int *pb)
{
    const char *q = pular_esp(arg, arg + na), *qf = arg + na;
    while (qf > q && eh_esp(qf[-1])) qf--;
    if (qf - q >= 3 && igual_n(q, "odd", 3)) { *pa = 2; *pb = 1; return; }
    if (qf - q >= 4 && igual_n(q, "even", 4)) { *pa = 2; *pb = 0; return; }
    int u, a = 0, b = 0;
    int v = num100(q, (int)(qf - q), &u);
    if (u && q + u < qf && q[u] == 'n') { a = v / 100; q += u + 1; }
    else if (q < qf && *q == 'n') { a = 1; q++; }
    else if (q + 1 < qf && (q[0] == '-' || q[0] == '+') && q[1] == 'n') { a = q[0] == '-' ? -1 : 1; q += 2; }
    else if (u) { b = v / 100; q = qf; }
    q = pular_esp(q, qf);
    if (q < qf && (*q == '+' || *q == '-')) { bool neg = *q == '-'; q = pular_esp(q + 1, qf); v = num100(q, (int)(qf - q), &u); b = neg ? -v / 100 : v / 100; }
    *pa = a; *pb = b;
}

static void por_nth2(composto_t *c, int a, int b, int modo)
{
    if (c->n_nth2 >= 3) { c->nunca = 1; return; }
    c->nth2[c->n_nth2].a = (int16_t)a; c->nth2[c->n_nth2].b = (int16_t)b; c->nth2[c->n_nth2].modo = (uint8_t)modo;
    c->n_nth2++; c->espec_extra++;
}

static bool eh_hex(char c) { return eh_dig(c) || ((c | 32) >= 'a' && (c | 32) <= 'f'); }

/* Un identificador de CSS (clase o id) sin sus escapes, como lo trae el atributo class del HTML: Tailwind
 * escribe `.md\:flex`, `.w-1\/2` o `.\31 0` para las clases "md:flex", "w-1/2" y "10" (D680; antes se
 * guardaba con la barra y no casaba nunca). */
static char *ident_css(motor_t *m, const char *s, int n)
{
    char *d = m_novo(m, n * 2 + 4);
    if (!d) return (char *)"";
    int k = 0;
    for (int i = 0; i < n;) {
        if (s[i] != '\\' || i + 1 >= n) { d[k++] = s[i++]; continue; }
        i++;
        if (!eh_hex(s[i])) { d[k++] = s[i++]; continue; }
        unsigned cp = 0; int dg = 0;
        while (i < n && dg < 6 && eh_hex(s[i])) { cp = cp * 16 + (unsigned)(eh_dig(s[i]) ? s[i] - '0' : (s[i] | 32) - 'a' + 10); i++; dg++; }
        if (i < n && eh_esp(s[i])) i++;
        if (!cp || cp > 0x10FFFF) cp = 0xFFFD;
        k += utf8_por(d + k, cp);
    }
    d[k] = 0;
    return d;
}

static bool ler_composto(motor_t *m, const char **ps, const char *f, composto_t *c)
{
    const char *s = *ps;
    bool algo = false;
    memset(c, 0, sizeof *c);
    while (s < f) {
        if (*s == '*') { s++; algo = true; continue; }
        if (eh_letra(*s) || *s == '-' || *s == '_') {
            int k = 0;
            while (s < f && (eh_letra(*s) || eh_dig(*s) || *s == '-' || *s == '_')) { if (k < 11) c->tag[k++] = minusc(*s); s++; }
            c->tag[k] = 0; algo = true; continue;
        }
        if (*s == '#' || *s == '.') {
            char t = *s++;
            const char *i0 = s;
            while (s < f && (eh_letra(*s) || eh_dig(*s) || *s == '-' || *s == '_' || *s == '\\' || (uint8_t)*s >= 0x80)) {
                if (*s == '\\' && s + 1 < f) {     /* \: \/ \. o \31 (con un espacio opcional detrás) */
                    s++;
                    if (eh_hex(*s)) { int dg = 0; while (s < f && dg < 6 && eh_hex(*s)) { s++; dg++; } if (s < f && eh_esp(*s)) s++; continue; }
                }
                s++;
            }
            char *nm = ident_css(m, i0, (int)(s - i0));
            if (t == '#') c->id = nm; else if (c->nc < 6) c->classes[c->nc++] = nm; else c->nunca = 1;
            algo = true; continue;
        }
        if (*s == '[') {
            s++;
            const char *a0 = pular_esp(s, f); s = a0;
            while (s < f && *s != ']' && *s != '=' && *s != '~' && *s != '^' && *s != '$' && *s != '*' && *s != '|' && !eh_esp(*s)) s++;
            char *nome = m_dup(m, a0, (int)(s - a0));
            for (char *p = nome; *p; p++) *p = minusc(*p);
            s = pular_esp(s, f);
            char op = 0; const char *val = NULL;
            if (s < f && *s != ']') {
                op = *s == '=' ? '=' : *s;
                if (*s != '=') s++;
                if (s < f && *s == '=') s++;
                s = pular_esp(s, f);
                if (s < f && (*s == '"' || *s == '\'')) {
                    char q = *s++; const char *v0 = s;
                    while (s < f && *s != q) s++;
                    val = m_dup(m, v0, (int)(s - v0));
                    if (s < f) s++;
                } else {
                    const char *v0 = s;
                    while (s < f && *s != ']' && !eh_esp(*s)) s++;
                    val = m_dup(m, v0, (int)(s - v0));
                }
            }
            bool ci = false;   /* [a="v" i] */
            while (s < f && *s != ']') { if ((*s | 32) == 'i') ci = true; s++; }
            if (s < f) s++;
            if (c->na < 3) { c->atr_nome[c->na] = nome; c->atr_valor[c->na] = val; c->atr_op[c->na] = op; if (ci && val) c->atr_ci |= (uint8_t)(1 << c->na); c->na++; }
            else c->nunca = 1;
            algo = true; continue;
        }
        if (*s == ':') {
            s++;
            bool elem = s < f && *s == ':';
            if (elem) s++;
            const char *p0 = s;
            while (s < f && (eh_letra(*s) || *s == '-')) s++;
            int np = (int)(s - p0);
            const char *arg = NULL; int na = 0;
            if (s < f && *s == '(') {
                int prof = 1; arg = ++s;
                while (s < f && prof) { if (*s == '(') prof++; else if (*s == ')') prof--; s++; }
                na = (int)(s - arg) - 1;
            }
            if (np == 6 && igual_n(p0, "before", 6)) { c->pseudo = 1; algo = true; continue; }
            if (np == 5 && igual_n(p0, "after", 5)) { c->pseudo = 2; algo = true; continue; }
            if (elem) { c->nunca = 1; algo = true; continue; }
            if (np == 11 && igual_n(p0, "first-child", 11)) c->primeiro = 1;
            else if (np == 10 && igual_n(p0, "last-child", 10)) c->ultimo = 1;
            else if (np == 4 && igual_n(p0, "root", 4)) c->raiz = 1;
            else if (np == 5 && igual_n(p0, "empty", 5)) c->vazio = 1;
            else if ((np == 4 && igual_n(p0, "link", 4)) || (np == 8 && igual_n(p0, "any-link", 8))) {
                if (c->na < 3) { c->atr_nome[c->na] = "href"; c->atr_op[c->na] = 0; c->na++; }
            }
            else if (np == 9 && igual_n(p0, "nth-child", 9) && arg) {
                c->tem_nth = 1;
                ler_nth(arg, na, &c->nth_a, &c->nth_b);
            }
            else if (np == 14 && igual_n(p0, "nth-last-child", 14) && arg) { int a, b; ler_nth(arg, na, &a, &b); por_nth2(c, a, b, 1); }
            else if (np == 11 && igual_n(p0, "nth-of-type", 11) && arg) { int a, b; ler_nth(arg, na, &a, &b); por_nth2(c, a, b, 2); }
            else if (np == 16 && igual_n(p0, "nth-last-of-type", 16) && arg) { int a, b; ler_nth(arg, na, &a, &b); por_nth2(c, a, b, 3); }
            else if (np == 13 && igual_n(p0, "first-of-type", 13)) por_nth2(c, 0, 1, 2);
            else if (np == 12 && igual_n(p0, "last-of-type", 12)) por_nth2(c, 0, 1, 3);
            else if (np == 12 && igual_n(p0, "only-of-type", 12)) { por_nth2(c, 0, 1, 2); por_nth2(c, 0, 1, 3); c->espec_extra--; }
            else if (np == 10 && igual_n(p0, "only-child", 10)) { c->primeiro = c->ultimo = 1; c->espec_extra--; }
            else if (np == 7 && igual_n(p0, "checked", 7)) { c->estado |= E_CHECKED; c->espec_extra++; }
            else if (np == 8 && igual_n(p0, "disabled", 8)) { c->estado |= E_DISABLED; c->espec_extra++; }
            else if (np == 7 && igual_n(p0, "enabled", 7)) { c->estado |= E_ENABLED; c->espec_extra++; }
            else if (np == 8 && igual_n(p0, "required", 8)) { c->estado |= E_REQUIRED; c->espec_extra++; }
            else if (np == 8 && igual_n(p0, "optional", 8)) { c->estado |= E_OPTIONAL; c->espec_extra++; }
            else if (arg && ((np == 3 && igual_n(p0, "not", 3)) || (np == 2 && igual_n(p0, "is", 2)) || (np == 5 && igual_n(p0, "where", 5)) ||
                             (np == 7 && igual_n(p0, "matches", 7)) || (np == 3 && igual_n(p0, "has", 3)))) {
                bool onde = np == 5;
                int tipo = np == 3 && (p0[0] | 32) == 'n' ? SUB_NOT : np == 3 ? SUB_HAS : SUB_IS;
                /* o caso de sempre, :is(.a) e :not(.a) com um só composto simples, fica no próprio composto (e no índice) */
                const char *q = pular_esp(arg, arg + na), *qf = arg + na;
                while (qf > q && eh_esp(qf[-1])) qf--;
                composto_t sub; const char *qq = q;
                bool simples = tipo != SUB_HAS && sub_prof < 3;
                if (simples) { sub_prof++; simples = ler_composto(m, &qq, qf, &sub) && qq == qf; sub_prof--; }
                if (simples && tipo == SUB_IS && !sub.id && !sub.na && !sub.primeiro && !sub.ultimo && !sub.tem_nth && !sub.raiz && !sub.vazio && !sub.nunca &&
                    !sub.nao_tag && !sub.nao_classe && !sub.pseudo && !sub.n_nth2 && !sub.estado && !sub.subs && (!sub.tag[0] || !c->tag[0]) && c->nc + sub.nc <= 6) {
                    if (sub.tag[0]) copia_texto(c->tag, sub.tag, sizeof c->tag);
                    for (int z = 0; z < sub.nc; z++) c->classes[c->nc++] = sub.classes[z];
                    if (onde) c->espec_extra -= (int16_t)sub.nc;   /* :where() não soma (a etiqueta, sim: fica a diferença de 1) */
                } else if (simples && tipo == SUB_NOT && !c->nao_classe && sub.nc == 1 && !sub.tag[0] && !sub.id && !sub.na && !sub.primeiro && !sub.ultimo && !sub.tem_nth &&
                           !sub.raiz && !sub.vazio && !sub.nunca && !sub.nao_tag && !sub.nao_classe && !sub.pseudo && !sub.n_nth2 && !sub.estado && !sub.subs) {
                    c->nao_classe = sub.classes[0];
                } else {
                    int esp = 0;
                    subsel_t *ss = ler_subsel(m, tipo, arg, na, &esp);
                    if (!ss || (!ss->n && tipo != SUB_NOT)) c->nunca = 1;
                    else {
                        ss->prox = c->subs; c->subs = ss;
                        if (!onde) c->espec_extra += (int16_t)(esp / 100 > 300 ? 300 : esp / 100);
                    }
                }
            } else if ((np == 7 && igual_n(p0, "visited", 7)) || (np == 4 && igual_n(p0, "lang", 4)) || (np == 3 && igual_n(p0, "dir", 3))) {
            } else c->nunca = 1;   /* :hover, :focus, :checked... */
            algo = true;
            continue;
        }
        break;
    }
    *ps = s;
    return algo;
}

static bool ler_seletor(motor_t *m, const char *s, const char *f, seletor_t *sel)
{
    memset(sel, 0, sizeof *sel);
    composto_t tmp[MAX_COMP]; int n = 0;
    char comb = 0;
    s = pular_esp(s, f);
    while (s < f) {
        if (n == MAX_COMP) return false;
        if (!ler_composto(m, &s, f, &tmp[n])) return false;
        tmp[n].comb = comb;
        n++;
        const char *a = s;
        s = pular_esp(s, f);
        if (s >= f) break;
        if (*s == '>' || *s == '+' || *s == '~') { comb = *s; s = pular_esp(s + 1, f); }
        else if (s > a) comb = ' ';
        else return false;
    }
    if (!n) return false;
    /* guarda da direita para a esquerda */
    for (int i = 0; i < n; i++) {
        sel->c[i] = tmp[n - 1 - i];
        sel->c[i].comb = tmp[n - 1 - i].comb;
        composto_t *c = &sel->c[i];
        sel->espec += (c->id ? 10000 : 0) + (c->nc + c->na + c->primeiro + c->ultimo + c->tem_nth + c->raiz + (c->nao_tag || c->nao_classe) + c->espec_extra) * 100 + (c->tag[0] ? 1 : 0);
    }
    sel->n = n;
    return true;
}

static bool tem_classe(const char *lista, const char *c)
{
    if (!lista) return false;
    int n = (int)tam_texto(c);
    for (const char *p = lista; *p;) {
        while (*p && eh_esp(*p)) p++;
        const char *i = p;
        while (*p && !eh_esp(*p)) p++;
        if (p - i == n && memcmp(i, c, (size_t)n) == 0) return true;
    }
    return false;
}

static no_m *irmao_ant(no_m *n) { for (n = n->ant; n; n = n->ant) if (!n->texto) return n; return NULL; }
static no_m *irmao_prox(no_m *n) { for (n = n->prox; n; n = n->prox) if (!n->texto) return n; return NULL; }

static bool bate_de(const seletor_t *s, int i, no_m *n);
static bool igual_ci(const char *a, const char *b) { for (; *a && *b; a++, b++) if (minusc(*a) != minusc(*b)) return false; return *a == *b; }

/* :checked, :disabled...: pelo atributo (o motor não tem estado de formulário além do que diz o HTML) */
static bool bate_estado(int est, no_m *n)
{
    bool campo = igual(n->tag, "input") || igual(n->tag, "select") || igual(n->tag, "textarea") || igual(n->tag, "button");
    if (est & E_CHECKED) { if (!(igual(n->tag, "input") && atributo_m(n, "checked")) && !(igual(n->tag, "option") && atributo_m(n, "selected"))) return false; }
    if (est & E_DISABLED) { if (!((campo || igual(n->tag, "option") || igual(n->tag, "fieldset")) && atributo_m(n, "disabled"))) return false; }
    if (est & E_ENABLED) { if (!campo || atributo_m(n, "disabled")) return false; }
    if (est & E_REQUIRED) { if (!campo || !atributo_m(n, "required")) return false; }
    if (est & E_OPTIONAL) { if (!campo || igual(n->tag, "button") || atributo_m(n, "required")) return false; }
    return true;
}

static int has_resto;   /* :has(): quantos nós ainda se podem visitar nesta página (a conta não pode explodir) */
static unsigned cont_cand, cont_bate, cont_decl, cont_var, cont_var_pasos, cont_aplicar;   /* diagnóstico de la cascada (cipo-web-real.md) */
static bool bate_has(const seletor_t *s, char comb, no_m *n)
{
    if (comb == '+' || comb == '~') {
        for (no_m *q = n->prox; q; q = q->prox) {
            if (q->texto) continue;
            if (bate_de(s, 0, q)) return true;
            if (comb == '+') break;
        }
        return false;
    }
    if (comb == '>') { for (no_m *q = n->filho; q; q = q->prox) if (!q->texto && bate_de(s, 0, q)) return true; return false; }
    for (no_m *q = n->filho; q && q != n;) {     /* descendentes, sem recursão */
        if (!q->texto) { if (--has_resto < 0) return false; if (bate_de(s, 0, q)) return true; }
        if (q->filho) q = q->filho;
        else { while (q != n && !q->prox) q = q->pai; if (q != n) q = q->prox; }
    }
    return false;
}

static bool bate_composto_m(const composto_t *c, no_m *n)
{
    if (n->texto || c->nunca || n->tag[0] == '#') return false;   /* o nó do documento não é elemento: `* html` nunca casa */
    if (c->tag[0] && !igual(c->tag, n->tag)) return false;
    if (c->id && (!n->id || !igual(c->id, n->id))) return false;
    for (int i = 0; i < c->nc; i++) if (!tem_classe(n->classe, c->classes[i])) return false;
    for (int i = 0; i < c->na; i++) {
        const char *v = atributo_m(n, c->atr_nome[i]);
        if (!v) return false;
        if (!c->atr_op[i]) continue;
        const char *w = c->atr_valor[i];
        int lv = (int)tam_texto(v), lw = (int)tam_texto(w);
        switch (c->atr_op[i]) {
        case '=': if (!(c->atr_ci & (1 << i) ? igual_ci(v, w) : igual(v, w))) return false; break;
        case '~': if (!tem_classe(v, w)) return false; break;
        case '^': if (lv < lw || memcmp(v, w, (size_t)lw)) return false; break;
        case '$': if (lv < lw || memcmp(v + lv - lw, w, (size_t)lw)) return false; break;
        case '*': { bool ok = false; for (int k = 0; k + lw <= lv; k++) if (!memcmp(v + k, w, (size_t)lw)) { ok = true; break; } if (!ok) return false; break; }
        case '|': if (!(igual(v, w) || (lv > lw && !memcmp(v, w, (size_t)lw) && v[lw] == '-'))) return false; break;
        default: return false;
        }
    }
    if (c->primeiro && irmao_ant(n)) return false;
    if (c->ultimo && irmao_prox(n)) return false;
    if (c->raiz && !(igual(n->tag, "html"))) return false;
    if (c->vazio && n->filho) return false;
    if (c->tem_nth) {
        int pos = 1;
        for (no_m *q = irmao_ant(n); q; q = irmao_ant(q)) pos++;
        int d = pos - c->nth_b;
        if (c->nth_a == 0) { if (d) return false; }
        else if (d % c->nth_a || d / c->nth_a < 0) return false;
    }
    if (c->nao_tag && igual(c->nao_tag, n->tag)) return false;
    if (c->nao_classe && tem_classe(n->classe, c->nao_classe)) return false;
    for (int k = 0; k < c->n_nth2; k++) {
        bool fim = c->nth2[k].modo & 1, tipo = c->nth2[k].modo & 2;
        int pos = 1;
        for (no_m *q = fim ? irmao_prox(n) : irmao_ant(n); q; q = fim ? irmao_prox(q) : irmao_ant(q)) if (!tipo || igual(q->tag, n->tag)) pos++;
        int d = pos - c->nth2[k].b, a = c->nth2[k].a;
        if (a == 0) { if (d) return false; }
        else if (d % a || d / a < 0) return false;
    }
    if (c->estado && !bate_estado(c->estado, n)) return false;
    for (const subsel_t *ss = c->subs; ss; ss = ss->prox) {
        bool algum = false;
        for (int k = 0; k < ss->n && !algum; k++) algum = ss->tipo == SUB_HAS ? bate_has(&ss->s[k], ss->comb[k], n) : bate_de(&ss->s[k], 0, n);
        if (algum == (ss->tipo == SUB_NOT)) return false;
    }
    return true;
}

static bool bate_de(const seletor_t *s, int i, no_m *n)
{
    if (!bate_composto_m(&s->c[i], n)) return false;
    if (i + 1 >= s->n) return true;
    char comb = s->c[i].comb;
    if (comb == '>') return n->pai && bate_de(s, i + 1, n->pai);
    if (comb == '+') { no_m *a = irmao_ant(n); return a && bate_de(s, i + 1, a); }
    if (comb == '~') { for (no_m *a = irmao_ant(n); a; a = irmao_ant(a)) if (bate_de(s, i + 1, a)) return true; return false; }
    for (no_m *a = n->pai; a; a = a->pai) if (bate_de(s, i + 1, a)) return true;
    return false;
}

/* ================================================================ folhas */

static unsigned hash_s(const char *s) { unsigned h = 2166136261u; while (*s) h = (h ^ (uint8_t)*s++) * 16777619u; return h; }
static unsigned hash_n(const char *s, int n) { unsigned h = 2166136261u; while (n-- > 0) h = (h ^ (uint8_t)*s++) * 16777619u; return h; }

/* D680: la tabla de baldes crece (se mantiene a menos de la mitad). Era fija de 4096 entradas: GitHub trae
 * más claves distintas (clases), la tabla se llenaba, las reglas de las últimas hojas no se indexaban
 * (se perdían: `.visuallyHidden` dejaba de valer) y cada búsqueda recorría las 4096 entradas. */
static bool baldes_crecer(motor_t *m)
{
    int nc = m->cap_baldes ? m->cap_baldes * 2 : 1024;
    balde_t *nb = m_novo(m, nc * (int)sizeof(balde_t));
    if (!nb) return false;
    for (int i = 0; i < m->cap_baldes; i++) {
        balde_t *b = &m->baldes[i];
        if (!b->chave) continue;
        unsigned j = b->h & (unsigned)(nc - 1);
        while (nb[j].chave) j = (j + 1) & (unsigned)(nc - 1);
        nb[j] = *b;
    }
    m->baldes = nb; m->cap_baldes = nc;
    return true;
}

static balde_t *balde(motor_t *m, const char *chave, bool criar)
{
    if (!m->cap_baldes && !criar) return NULL;
    if (criar && (m->n_baldes + 1) * 2 > m->cap_baldes && !baldes_crecer(m)) return NULL;
    unsigned h = hash_s(chave), msk = (unsigned)(m->cap_baldes - 1);
    for (unsigned i = h & msk;; i = (i + 1) & msk) {
        balde_t *b = &m->baldes[i];
        if (!b->chave) {
            if (!criar) return NULL;
            b->chave = m_dup(m, chave, (int)tam_texto(chave));
            b->h = h;
            m->n_baldes++;
            return b;
        }
        if (b->h == h && igual(b->chave, chave)) return b;
    }
}

/* ¿Algún compuesto del selector no puede casar nunca (:hover, ::placeholder...)? Esas reglas no se indexan. */
static bool sel_nunca(const seletor_t *s)
{
    for (int i = 0; i < s->n; i++) if (s->c[i].nunca) return true;
    return false;
}

/* Cada regla va a un solo balde, por el compuesto de más a la derecha (como los motores de verdad): id, primera
 * clase, etiqueta, primer atributo ("[nombre") o :root ("html"); si no hay nada de eso, a la lista universal. */
static void indexar(motor_t *m, int r)
{
    composto_t *c = &m->regras[r].sel.c[0];
    char ch[80];
    if (sel_nunca(&m->regras[r].sel)) return;
    /* las claves de más de 76 caracteres no caben en ch: esas reglas van a la lista universal */
    if (c->id && tam_texto(c->id) < 77) formatar_texto(ch, sizeof ch, "#%s", c->id);
    else if (c->nc && tam_texto(c->classes[0]) < 77) formatar_texto(ch, sizeof ch, ".%s", c->classes[0]);
    else if (c->tag[0]) copia_texto(ch, c->tag, sizeof ch);
    else if (!c->id && !c->nc && c->na && c->atr_nome[0][0] && tam_texto(c->atr_nome[0]) < 77) formatar_texto(ch, sizeof ch, "[%s", c->atr_nome[0]);
    else if (!c->id && !c->nc && c->raiz) copia_texto(ch, "html", sizeof ch);
    else {
        crescer_v(m, (void **)&m->univ, &m->cap_univ, m->n_univ + 1, sizeof(int));
        m->univ[m->n_univ++] = r;
        return;
    }
    balde_t *b = balde(m, ch, true);
    if (!b) return;
    if (!crescer_v(m, (void **)&b->regras, &b->cap, b->n + 1, sizeof(int))) return;
    b->regras[b->n++] = r;
}

static int ler_decls(motor_t *m, const char *s, int n, decl_t *out, int max)
{
    int k = 0, i = 0;
    while (i < n && k < max) {
        while (i < n && (eh_esp(s[i]) || s[i] == ';')) i++;
        int p0 = i;
        while (i < n && s[i] != ':' && s[i] != ';') i++;
        if (i >= n || s[i] != ':') { while (i < n && s[i] != ';') i++; continue; }
        int p1 = i;
        while (p1 > p0 && eh_esp(s[p1 - 1])) p1--;
        i++;
        int v0 = i, prof = 0;
        while (i < n && (prof || s[i] != ';')) {
            if (s[i] == '(') prof++;
            else if (s[i] == ')') prof--;
            else if (s[i] == '"' || s[i] == '\'') { char q = s[i++]; while (i < n && s[i] != q) i++; }
            i++;
        }
        int v1 = i < n ? i : n;
        while (v1 > v0 && eh_esp(s[v1 - 1])) v1--;
        while (v0 < v1 && eh_esp(s[v0])) v0++;
        bool imp = false;
        if (v1 - v0 >= 10 && igual_n(s + v1 - 10, "!important", 10)) { imp = true; v1 -= 10; while (v1 > v0 && eh_esp(s[v1 - 1])) v1--; }
        int prop = achar_prop(s + p0, p1 - p0);
        if (!prop) continue;
        if (prop == PR_CUSTOM) {
            /* "--nome:valor" num valor só */
            int tn = p1 - p0, tv = v1 - v0;
            char *x = m_novo(m, tn + tv + 2);
            if (!x) continue;
            memcpy(x, s + p0, (size_t)tn); x[tn] = 0;
            memcpy(x + tn + 1, s + v0, (size_t)tv); x[tn + 1 + tv] = 0;
            out[k].valor = x;
        } else out[k].valor = m_dup(m, s + v0, v1 - v0);
        out[k].prop = prop;
        out[k].importante = imp;
        k++;
    }
    return k;
}

static bool media_ok(motor_t *m, const char *s, int n);

static void ler_folha(motor_t *m, const char *s, int n, int prof);

/* @supports: (propriedade: valor) vale se o motor conhece a propriedade; com
 * not, and, or e parênteses (D271). selector() e o resto que não se entende
 * contam como verdadeiros, como antes. */
static bool supports_ok(const char *s, int n, int prof)
{
    bool res = true, tem = false, ou = false, nao = false;
    int i = 0;
    while (i < n) {
        while (i < n && eh_esp(s[i])) i++;
        if (i >= n) break;
        if (s[i] == '(') {
            int f = i + 1, p = 1;
            while (f < n && p) { if (s[f] == '(') p++; else if (s[f] == ')') p--; f++; }
            const char *q = s + i + 1; int nq = f - i - 2;
            while (nq > 0 && eh_esp(*q)) { q++; nq--; }
            bool r = true;
            if (nq > 0 && (q[0] == '(' || (nq > 4 && igual_n(q, "not", 3) && (eh_esp(q[3]) || q[3] == '(')))) r = prof < 4 ? supports_ok(q, nq, prof + 1) : true;
            else {
                int dp = 0;
                while (dp < nq && q[dp] != ':') dp++;
                int np = dp;
                while (np && eh_esp(q[np - 1])) np--;
                if (dp < nq) r = achar_prop(q, np) != PR_NADA;
            }
            if (nao) { r = !r; nao = false; }
            res = !tem ? r : ou ? (res || r) : (res && r);
            tem = true;
            i = f;
            continue;
        }
        int w0 = i;
        while (i < n && !eh_esp(s[i]) && s[i] != '(') i++;
        int nw = i - w0;
        if (nw == 3 && igual_n(s + w0, "not", 3)) nao = true;
        else if (nw == 2 && igual_n(s + w0, "or", 2)) ou = true;
        else if (nw == 3 && igual_n(s + w0, "and", 3)) ou = false;
        else if (i < n && s[i] == '(') {     /* selector(...), font-tech(...): salta o argumento */
            int p = 1; i++;
            while (i < n && p) { if (s[i] == '(') p++; else if (s[i] == ')') p--; i++; }
            bool r = !nao; nao = false;
            res = !tem ? r : ou ? (res || r) : (res && r);
            tem = true;
        }
        if (i == w0) i++;
    }
    return res;
}

/* @keyframes nome { 0% { ... } 50% { ... } to { ... } }
 * Cada quadro fica com a sua percentagem (x100 de percentagem) e as suas
 * declarações. */
static void ler_keyframes(motor_t *m, const char *cab, int nc, const char *s, int n)
{
    while (nc && eh_esp(cab[nc - 1])) nc--;
    while (nc && eh_esp(cab[0])) { cab++; nc--; }   /* o nome não leva espaços */
    if (!nc) return;
    char nome[64];
    int nk = nc < 63 ? nc : 63;
    memcpy(nome, cab, (size_t)nk); nome[nk] = 0;
    int ia = -1;
    for (int i = 0; i < m->n_anims; i++) if (igual(m->anims[i].nome, nome)) { ia = i; break; }
    if (ia < 0) {
        if (m->n_anims >= 32) return;
        if (!crescer_v(m, (void **)&m->anims, &m->cap_anims, m->n_anims + 1, sizeof(anim_m))) return;
        ia = m->n_anims++;
        memset(&m->anims[ia], 0, sizeof(anim_m));
        m->anims[ia].nome = m_dup(m, nome, (int)tam_texto(nome));
    }
    int i = 0;
    while (i < n) {
        while (i < n && eh_esp(s[i])) i++;
        int ini = i;
        while (i < n && s[i] != '{' && s[i] != ';') i++;
        if (i >= n) break;
        if (s[i] == ';') { i++; continue; }
        int fim_sel = i;
        int b0 = ++i, nivel = 1;
        while (i < n && nivel) { if (s[i] == '{') nivel++; else if (s[i] == '}') nivel--; i++; }
        int b1 = nivel ? n : i - 1;
        /* o seletor: uma lista de percentagens (ou from/to) */
        int pcts[8], np = 0;
        const char *ss = s + ini, *sf = s + fim_sel;
        while (ss < sf && np < 8) {
            const char *a = ss;
            while (a < sf && (eh_esp(*a) || *a == ',')) a++;
            const char *b = a;
            while (b < sf && *b != ',') b++;
            const char *z = b;
            while (z > a && eh_esp(z[-1])) z--;
            int pct = -1;
            if (z - a == 4 && igual_n(a, "from", 4)) pct = 0;
            else if (z - a == 2 && igual_n(a, "to", 2)) pct = 10000;
            else {
                int u; int x = num100(a, (int)(z - a), &u);
                if (u) {
                    if (u < z - a && a[u] == '%') pct = x;            /* x100 da percentagem */
                    else if (u == z - a) pct = x * 100;                /* número: 0..1 -> 0..10000 */
                }
            }
            if (pct >= 0) { if (pct > 10000) pct = 10000; pcts[np++] = pct; }
            ss = b + 1;
        }
        /* as declarações do quadro */
        static decl_t dd[64];
        int k = ler_decls(m, s + b0, b1 - b0, dd, 64);
        if (!k) continue;
        decl_t *d = m_novo(m, k * (int)sizeof(decl_t));
        if (!d) continue;
        memcpy(d, dd, (size_t)k * sizeof(decl_t));
        for (int p = 0; p < np; p++) {
            if (!crescer_v(m, (void **)&m->anims[ia].q, &m->anims[ia].cap, m->anims[ia].nq + 1, sizeof(quadro_m))) return;
            quadro_m *q = &m->anims[ia].q[m->anims[ia].nq++];
            q->pct = pcts[p]; q->d = d; q->nd = k;
        }
    }
    /* os quadros por ordem de percentagem */
    quadro_m *q = m->anims[ia].q;
    for (int a = 1; a < m->anims[ia].nq; a++) {
        quadro_m x = q[a];
        int b = a - 1;
        while (b >= 0 && q[b].pct > x.pct) { q[b + 1] = q[b]; b--; }
        q[b + 1] = x;
    }
}

/* ---- Anidamiento CSS (D489): .a { color: red; &:hover { ... } .b { ... } @media (...) { ... } } ---- */
static int sel_partes(const char *s, int n, const char **p, int *t, int max)
{
    int k = 0, prof = 0, ini = 0;
    for (int i = 0; i <= n; i++) {
        if (i < n && (s[i] == '(' || s[i] == '[')) prof++;
        else if (i < n && (s[i] == ')' || s[i] == ']')) prof--;
        if (i == n || (s[i] == ',' && !prof)) {
            int a = ini, b = i;
            while (a < b && eh_esp(s[a])) a++;
            while (b > a && eh_esp(s[b - 1])) b--;
            if (b > a && k < max) { p[k] = s + a; t[k] = b - a; k++; }
            ini = i + 1;
        }
    }
    return k;
}

/* El selector de una regla anidada: cada "&" del hijo se cambia por el del padre; sin "&" va detrás del
 * padre como descendiente. Con listas de selectores salen todas las combinaciones. */
static char *sel_anid(motor_t *m, const char *par, int npar, const char *fil, int nfil, int *nout)
{
    const char *pp[16], *pf[16]; int tp[16], tf[16];
    int kp = sel_partes(par, npar, pp, tp, 16), kf = sel_partes(fil, nfil, pf, tf, 16);
    if (!kp || !kf) return NULL;
    int cap = 8;
    for (int f = 0; f < kf; f++) for (int p = 0; p < kp; p++) {
        int amp = 0;
        for (int i = 0; i < tf[f]; i++) if (pf[f][i] == '&') amp++;
        cap += amp ? tf[f] + amp * tp[p] + 3 : tp[p] + tf[f] + 4;
    }
    if (cap > 16384) return NULL;
    char *o = m_novo(m, cap);
    if (!o) return NULL;
    int w = 0;
    for (int f = 0; f < kf; f++) for (int p = 0; p < kp; p++) {
        if (w) { o[w++] = ','; o[w++] = ' '; }
        bool amp = false;
        for (int i = 0; i < tf[f]; i++) if (pf[f][i] == '&') amp = true;
        if (!amp) { memcpy(o + w, pp[p], (size_t)tp[p]); w += tp[p]; o[w++] = ' '; }
        for (int i = 0; i < tf[f]; i++) {
            if (pf[f][i] == '&') { memcpy(o + w, pp[p], (size_t)tp[p]); w += tp[p]; }
            else o[w++] = pf[f][i];
        }
    }
    o[w] = 0;
    *nout = w;
    return o;
}

static int em_camada;   /* > 0 mientras se lee el interior de un @layer */

static void ler_regra_plana(motor_t *m, const char *sel, int ns, const char *d, int nd);
static void ler_regra(motor_t *m, const char *sel, int ns, const char *d, int nd)
{
    bool aninhada = false;
    for (int i = 0; i < nd && !aninhada; i++) {
        if (d[i] == '{') aninhada = true;
        else if (d[i] == '"' || d[i] == '\'') { char q = d[i++]; while (i < nd && d[i] != q) i++; }
        else if (d[i] == '(') { int pr = 1; i++; while (i < nd && pr) { if (d[i] == '(') pr++; else if (d[i] == ')') pr--; i++; } i--; }
    }
    if (!aninhada) { ler_regra_plana(m, sel, ns, d, nd); return; }
    static int prof_aninho;
    if (prof_aninho > 6) return;
    /* primera pasada: las declaraciones propias (sin lo anidado) */
    char *plano = m_novo(m, nd + 2);
    if (!plano) return;
    int np = 0, i = 0, ini = 0;
    while (i < nd) {
        char c = d[i];
        if (c == '"' || c == '\'') { i++; while (i < nd && d[i] != c) i++; i++; continue; }
        if (c == '(') { int pr = 1; i++; while (i < nd && pr) { if (d[i] == '(') pr++; else if (d[i] == ')') pr--; i++; } continue; }
        if (c == ';') { memcpy(plano + np, d + ini, (size_t)(i + 1 - ini)); np += i + 1 - ini; i++; ini = i; continue; }
        if (c == '{') {      /* salta el bloque anidado */
            int nivel = 1; i++;
            while (i < nd && nivel) {
                if (d[i] == '{') nivel++; else if (d[i] == '}') nivel--;
                else if (d[i] == '"' || d[i] == '\'') { char q = d[i++]; while (i < nd && d[i] != q) i++; }
                i++;
            }
            ini = i;
            continue;
        }
        i++;
    }
    if (ini < nd) { memcpy(plano + np, d + ini, (size_t)(nd - ini)); np += nd - ini; }
    plano[np] = 0;
    ler_regra_plana(m, sel, ns, plano, np);
    /* segunda pasada: cada regla anidada */
    prof_aninho++;
    i = 0; ini = 0;
    while (i < nd) {
        char c = d[i];
        if (c == '"' || c == '\'') { i++; while (i < nd && d[i] != c) i++; i++; continue; }
        if (c == '(') { int pr = 1; i++; while (i < nd && pr) { if (d[i] == '(') pr++; else if (d[i] == ')') pr--; i++; } continue; }
        if (c == ';') { i++; ini = i; continue; }
        if (c == '}') { i++; ini = i; continue; }
        if (c == '{') {
            int s0 = ini, s1 = i, b0 = i + 1, nivel = 1; i++;
            while (i < nd && nivel) {
                if (d[i] == '{') nivel++; else if (d[i] == '}') nivel--;
                else if (d[i] == '"' || d[i] == '\'') { char q = d[i++]; while (i < nd && d[i] != q) i++; }
                i++;
            }
            int b1 = nivel ? nd : i - 1;
            while (s0 < s1 && eh_esp(d[s0])) s0++;
            while (s1 > s0 && eh_esp(d[s1 - 1])) s1--;
            ini = i;
            if (s1 <= s0) continue;
            if (d[s0] == '@') {      /* @media / @supports dentro de la regla: sus declaraciones van con el mismo selector */
                int nc = s1 - s0;
                bool vale = false;
                if (nc >= 6 && igual_n(d + s0, "@media", 6)) vale = media_ok(m, d + s0 + 6, nc - 6);
                else if (nc >= 9 && igual_n(d + s0, "@supports", 9)) vale = supports_ok(d + s0 + 9, nc - 9, 0);
                else if (nc >= 6 && igual_n(d + s0, "@layer", 6)) vale = true;
                else if (nc >= 10 && igual_n(d + s0, "@container", 10)) vale = true;
                if (vale) ler_regra(m, sel, ns, d + b0, b1 - b0);
                continue;
            }
            int nsel = 0;
            char *comp = sel_anid(m, sel, ns, d + s0, s1 - s0, &nsel);
            if (comp) ler_regra(m, comp, nsel, d + b0, b1 - b0);
            continue;
        }
        i++;
    }
    prof_aninho--;
}

static void ler_regra_plana(motor_t *m, const char *sel, int ns, const char *d, int nd)
{
    /* hasta 4096 declaraciones por regla: el tema de GitHub (Primer) trae ~1900 propiedades personalizadas en una sola (cipo-web-real.md) */
    static decl_t tmp[4096];
    int k = ler_decls(m, d, nd, tmp, 4096);
    if (!k) return;
    decl_t *dd = m_novo(m, k * (int)sizeof(decl_t));
    if (!dd) return;
    memcpy(dd, tmp, (size_t)k * sizeof(decl_t));
    /* lista de seletores separados por vírgula */
    const char *f = sel + ns;
    for (const char *a = sel; a < f;) {
        const char *b = a; int prof = 0;
        while (b < f && (prof || *b != ',')) { if (*b == '(') prof++; else if (*b == ')') prof--; b++; }
        if (!crescer_v(m, (void **)&m->regras, &m->cap_regras, m->n_regras + 1, sizeof(regra_m))) return;
        regra_m *r = &m->regras[m->n_regras];
        if (ler_seletor(m, a, b, &r->sel)) {
            r->d = dd; r->nd = k; r->ordem = m->n_regras; r->camada = em_camada > 0;
            indexar(m, m->n_regras);
            m->n_regras++;
        }
        a = b + 1;
    }
}

/* Folha de estilo. As regras dentro de @media só entram se a mídia vale
 * para a largura atual (o motor relê as folhas quando a largura muda). */
static int ler_peso(const char *v);
static int ler_peso_de(const char *v, int pai);
static int ler_largura(const char *v);
/* primeiro url(...) do valor; aceita aspas (data: com aspas do outro tipo dentro) */
static const char *ler_url(const char *v, int *n)
{
    const char *u = v;
    for (; *u; u++) if (igual_n(u, "url(", 4)) break;
    if (!*u) return NULL;
    u += 4;
    while (*u == ' ') u++;
    const char *f;
    if (*u == '"' || *u == '\'') { char q = *u++; f = u; while (*f && *f != q) f++; }
    else { f = u; while (*f && *f != ')') f++; while (f > u && f[-1] == ' ') f--; }
    *n = (int)(f - u);
    return *n > 0 ? u : NULL;
}
static const char *base_folha; static int ler_folha_sem_faces;   /* URL da folha sendo lida (url() de @font-face é relativo a ela) */
static void juntar(const char *base, const char *rel, char *s, int max);
/* @font-face: guarda família, peso, estilo e a melhor fonte de src (woff2 > woff > ttf) */
static void ler_font_face(motor_t *m, const char *s, int n)
{
    char fam[40] = ""; int peso = 0, ital = 0, util = 1, p_min = 400, p_max = 400, l_min = 1000, l_max = 1000;
    const char *melhor = NULL; int mn = 0, mnota = -1;
    int i = 0;
    while (i < n) {
        while (i < n && (eh_esp(s[i]) || s[i] == ';')) i++;
        int k0 = i; while (i < n && s[i] != ':' && s[i] != ';') i++;
        if (i >= n || s[i] != ':') break;
        int k1 = i++;
        while (k1 > k0 && eh_esp(s[k1 - 1])) k1--;
        int v0 = i, dentro = 0;
        while (i < n && (s[i] != ';' || dentro)) { if (s[i] == '(') dentro++; else if (s[i] == ')') dentro--; else if (s[i] == '"' || s[i] == '\'') { char q = s[i++]; while (i < n && s[i] != q) i++; } i++; }
        int v1 = i;
        while (v0 < v1 && eh_esp(s[v0])) v0++;
        const char *ch = s + k0; int nk = k1 - k0;
        if (nk == 11 && igual_n(ch, "font-family", 11)) {
            int a = v0, b = v1; while (b > a && eh_esp(s[b - 1])) b--;
            if (a < b && (s[a] == '"' || s[a] == '\'')) { a++; if (b > a && (s[b - 1] == '"' || s[b - 1] == '\'')) b--; }
            int k = b - a < 39 ? b - a : 39; memcpy(fam, s + a, (size_t)k); fam[k] = 0;
        } else if (nk == 11 && igual_n(ch, "font-weight", 11)) {
            char w[32]; int k = v1 - v0 < 31 ? v1 - v0 : 31; memcpy(w, s + v0, (size_t)k); w[k] = 0;
            while (k && eh_esp(w[k - 1])) w[--k] = 0;
            char *sp = acha_char(w, ' ');
            if (sp) { *sp = 0; int a = ler_peso_de(w, 400), b = ler_peso_de(sp + 1, 400); if (a > 0 && b > 0) { p_min = a < b ? a : b; p_max = a < b ? b : a; } }
            else { int a = ler_peso_de(w, 400); if (a > 0) p_min = p_max = a; }
            peso = p_min >= 600;
        } else if (nk == 12 && igual_n(ch, "font-stretch", 12)) {
            char w[40]; int k = v1 - v0 < 39 ? v1 - v0 : 39; memcpy(w, s + v0, (size_t)k); w[k] = 0;
            while (k && eh_esp(w[k - 1])) w[--k] = 0;
            char *sp = acha_char(w, ' ');
            if (sp) { *sp = 0; int a = ler_largura(w), b = ler_largura(sp + 1); if (a > 0 && b > 0) { l_min = a < b ? a : b; l_max = a < b ? b : a; } }
            else { int a = ler_largura(w); if (a > 0) l_min = l_max = a; }
        } else if (nk == 10 && igual_n(ch, "font-style", 10)) ital = igual_n(s + v0, "italic", 6) || igual_n(s + v0, "oblique", 7);
        else if (nk == 13 && igual_n(ch, "unicode-range", 13)) {
            /* só as faces que cobrem o latim básico (A = U+41) */
            util = 0;
            for (int j = v0; j < v1; j++) {
                if ((s[j] | 32) != 'u' || j + 1 >= v1 || s[j + 1] != '+') continue;
                unsigned a = 0, b; int q = j + 2;
                while (q < v1 && ((s[q] >= '0' && s[q] <= '9') || ((s[q] | 32) >= 'a' && (s[q] | 32) <= 'f'))) { a = a * 16 + (unsigned)(s[q] <= '9' ? s[q] - '0' : (s[q] | 32) - 'a' + 10); q++; }
                b = a;
                if (q < v1 && s[q] == '-') { b = 0; q++; while (q < v1 && ((s[q] >= '0' && s[q] <= '9') || ((s[q] | 32) >= 'a' && (s[q] | 32) <= 'f'))) { b = b * 16 + (unsigned)(s[q] <= '9' ? s[q] - '0' : (s[q] | 32) - 'a' + 10); q++; } }
                if (a <= 0x41 && b >= 0x41) util = 1;
            }
        } else if (nk == 3 && igual_n(ch, "src", 3)) {
            for (int j = v0; j + 4 < v1; j++) {
                if (!igual_n(s + j, "url(", 4)) continue;
                int a = j + 4; while (a < v1 && (s[a] == ' ' || s[a] == '"' || s[a] == '\'')) a++;
                int b = a; while (b < v1 && s[b] != ')' && s[b] != '"' && s[b] != '\'') b++;
                int fim = b; while (fim < v1 && s[fim] != ',') fim++;
                int nota = 0;
                for (int q = a; q < fim; q++) {
                    if (igual_n(s + q, "woff2", 5)) { nota = 3; break; }
                    if (igual_n(s + q, "woff", 4)) nota = 2;
                    else if (!nota && (igual_n(s + q, "truetype", 8) || igual_n(s + q, ".ttf", 4))) nota = 1;
                    else if (igual_n(s + q, "opentype", 8) || igual_n(s + q, ".otf", 4) || igual_n(s + q, ".eot", 4) || igual_n(s + q, ".svg", 4)) { nota = -1; break; }
                }
                if (igual_n(s + a, "data:", 5)) nota = -1;
                if (nota > mnota) { mnota = nota; melhor = s + a; mn = b - a; }
                j = fim;
            }
        }
    }
    if (!fam[0] || !melhor || mnota <= 0 || !util || m->n_faces >= 40) return;
    int f = -1;
    for (int k = 0; k < m->n_fams; k++) if (igual(m->fams[k], fam)) f = k;
    if (f < 0) { if (m->n_fams >= 16) return; f = m->n_fams++; copia_texto(m->fams[f], fam, sizeof m->fams[f]); }
    char rel[400], u[600];
    int k = mn < 399 ? mn : 399; memcpy(rel, melhor, (size_t)k); rel[k] = 0;
    juntar(base_folha ? base_folha : m->url, rel, u, sizeof u);
    for (int q = 0; q < m->n_faces; q++)
        if (m->faces[q].fam == f && m->faces[q].p_min == p_min && m->faces[q].p_max == p_max && m->faces[q].italico == ital &&
            m->faces[q].l_min == l_min && m->faces[q].l_max == l_max) return;
    memset(&m->faces[m->n_faces], 0, sizeof m->faces[0]);
    m->faces[m->n_faces].fam = (int8_t)f; m->faces[m->n_faces].peso = (uint8_t)peso; m->faces[m->n_faces].italico = (uint8_t)ital;
    m->faces[m->n_faces].p_min = (uint16_t)p_min; m->faces[m->n_faces].p_max = (uint16_t)p_max;
    m->faces[m->n_faces].l_min = (uint16_t)l_min; m->faces[m->n_faces].l_max = (uint16_t)l_max;
    m->faces[m->n_faces].url = m_dup(m, u, (int)tam_texto(u)); m->faces[m->n_faces].f = NULL; m->faces[m->n_faces].tentou = 0;
    m->n_faces++;
}

static void ler_folha(motor_t *m, const char *s, int n, int prof)
{
    int i = 0;
    while (i < n) {
        while (i < n && (eh_esp(s[i]) || s[i] == ';')) i++;
        if (i + 1 < n && s[i] == '/' && s[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++;
            i += 2;
            continue;
        }
        if (i >= n) break;
        if (s[i] == '<' || s[i] == '-') { if (i + 3 < n && (igual_n(s + i, "<!--", 4) || igual_n(s + i, "-->", 3))) { i += s[i] == '<' ? 4 : 3; continue; } }
        int ini = i;
        while (i < n && s[i] != '{' && s[i] != ';') {
            if (s[i] == '"' || s[i] == '\'') { char q = s[i++]; while (i < n && s[i] != q) i++; }
            i++;
        }
        if (i >= n) break;
        if (s[i] == ';') { i++; continue; }   /* @import, @charset: ignorados */
        int cab_fim = i;
        /* acha o fim do bloco */
        int b0 = ++i, nivel = 1;
        while (i < n && nivel) {
            if (s[i] == '{') nivel++;
            else if (s[i] == '}') nivel--;
            else if (s[i] == '"' || s[i] == '\'') { char q = s[i++]; while (i < n && s[i] != q) i++; }
            else if (s[i] == '/' && i + 1 < n && s[i + 1] == '*') { i += 2; while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++; i++; }
            i++;
        }
        int b1 = nivel ? n : i - 1;
        const char *cab = s + ini; int nc = cab_fim - ini;
        while (nc && eh_esp(cab[nc - 1])) nc--;
        if (nc && cab[0] == '@') {
            if (nc >= 10 && igual_n(cab, "@font-face", 10)) { if (!ler_folha_sem_faces) ler_font_face(m, s + b0, b1 - b0); continue; }
            if (nc >= 10 && igual_n(cab, "@keyframes", 10)) { ler_keyframes(m, cab + 10, nc - 10, s + b0, b1 - b0); continue; }
            if (nc >= 10 && igual_n(cab, "@-webkit-keyframes", 17)) { ler_keyframes(m, cab + 17, nc - 17, s + b0, b1 - b0); continue; }
            if (prof < 4 && nc >= 6 && igual_n(cab, "@media", 6)) { if (media_ok(m, cab + 6, nc - 6)) ler_folha(m, s + b0, b1 - b0, prof + 1); }
            else if (prof < 4 && nc >= 9 && igual_n(cab, "@supports", 9)) { if (supports_ok(cab + 9, nc - 9, 0)) ler_folha(m, s + b0, b1 - b0, prof + 1); }
            else if (prof < 4 && nc >= 6 && igual_n(cab, "@layer", 6)) { em_camada++; ler_folha(m, s + b0, b1 - b0, prof + 1); em_camada--; }
            else if (prof < 4 && nc >= 10 && igual_n(cab, "@container", 10))
                ler_folha(m, s + b0, b1 - b0, prof + 1);
            continue;
        }
        if (nc) ler_regra(m, cab, nc, s + b0, b1 - b0);
    }
}

static bool media_ok(motor_t *m, const char *s, int n)
{
    /* vírgula = "ou" */
    for (int a = 0; a < n;) {
        int b = a, prof = 0;
        while (b < n && (prof || s[b] != ',')) { if (s[b] == '(') prof++; else if (s[b] == ')') prof--; b++; }
        bool ok = true, nao = false;
        int i = a;
        while (i < b) {
            while (i < b && eh_esp(s[i])) i++;
            if (i >= b) break;
            if (s[i] == '(') {
                int f = i + 1, p = 1;
                while (f < b && p) { if (s[f] == '(') p++; else if (s[f] == ')') p--; f++; }
                const char *q = s + i + 1; int nq = f - i - 2;
                int dp = 0;
                while (dp < nq && q[dp] != ':' && q[dp] != '<' && q[dp] != '>') dp++;
                medida_t md = { 0, U_AUTO };
                int v = 0;
                if (dp < nq && q[dp] == ':' && ler_medida_m(q + dp + 1, nq - dp - 1, &md)) v = md.u == U_EM || md.u == U_REM ? md.v * rem_px / 100 : md.v;
                const char *nm = q; int nn = dp;
                while (nn && eh_esp(nm[nn - 1])) nn--;
                bool r = true;
                if (nn == 9 && igual_n(nm, "min-width", 9)) r = m->vw >= v;
                else if (nn == 9 && igual_n(nm, "max-width", 9)) r = m->vw <= v;
                else if (nn == 10 && igual_n(nm, "min-height", 10)) r = m->vh >= v;
                else if (nn == 10 && igual_n(nm, "max-height", 10)) r = m->vh <= v;
                else if (nn == 11 && igual_n(nm, "orientation", 11)) r = dp + 1 < nq && (q[dp + 1 + (q[dp + 1] == ' ')] == 'l') == (m->vw >= m->vh);
                else if (nn == 20 && igual_n(nm, "prefers-color-scheme", 20)) { const char *w = q + dp + 1; while (eh_esp(*w)) w++; r = *w == 'l'; }
                else if (nn == 22 && igual_n(nm, "prefers-reduced-motion", 22)) r = false;
                else if ((nn == 5 && igual_n(nm, "hover", 5)) || (nn == 7 && igual_n(nm, "pointer", 7))) r = true;
                else if (dp < nq && (q[dp] == '<' || q[dp] == '>')) {   /* (width >= 600px) */
                    bool maior = q[dp] == '>';
                    int e = dp + 1; if (e < nq && q[e] == '=') e++;
                    if (ler_medida_m(q + e, nq - e, &md)) { v = md.v; r = maior ? m->vw >= v : m->vw <= v; }
                } else r = false;
                ok = ok && r;
                i = f;
                continue;
            }
            int w0 = i;
            while (i < b && !eh_esp(s[i]) && s[i] != '(') i++;
            int nw = i - w0;
            if (nw == 3 && igual_n(s + w0, "not", 3)) nao = true;
            else if (nw == 5 && igual_n(s + w0, "print", 5)) ok = false;
            else if (nw == 6 && igual_n(s + w0, "speech", 6)) ok = false;
        }
        if (nao) ok = !ok;
        if (ok) return true;
        a = b + 1;
    }
    return false;
}

static const char folha_padrao[] =
    "html,body,div,p,h1,h2,h3,h4,h5,h6,ul,ol,dl,dt,dd,form,section,article,header,footer,nav,main,aside,figure,figcaption,"
    "blockquote,pre,address,hr,fieldset,legend,details,summary,center,menu,dialog,hgroup,search,optgroup{display:block}"
    "head,script,style,link,meta,title,template,noscript,base,datalist,param,source,track,area,map,[hidden],option{display:none}"
    "input[type=hidden],dialog:not([open]),audio:not([controls]),[data-sagui-fuera]{display:none !important}"   /* data-sagui-fuera: elemento.remove() (D271) */
    "dialog{position:absolute;left:0;right:0;margin:auto;width:fit-content;border:2px solid #000;padding:1em;background-color:#fff;color:#000}"
    /* showModal() (qjs_dom.js) marca el diálogo: va fijo y centrado en la ventana, como dialog:modal en el html.css de los navegadores (D680) */
    "dialog[data-sagui-modal]{position:fixed;top:0;bottom:0;max-width:calc(100% - 2em - 6px);max-height:calc(100% - 2em - 6px);overflow:auto;z-index:2147483647}"
    "li{display:list-item}table{display:table}thead,tbody,tfoot{display:table-row-group}tr{display:table-row}"
    "td,th{display:table-cell;padding:2px 4px}th{font-weight:bold;text-align:center}caption{display:table-caption;text-align:center}"
    "body{margin:8px;color:#000}p,dl,ul,ol,menu,pre,fieldset{margin:1em 0}blockquote,figure{margin:1em 40px}"
    "h1{font-size:2em;margin:.67em 0;font-weight:bold}h2{font-size:1.5em;margin:.83em 0;font-weight:bold}"
    "h3{font-size:1.17em;margin:1em 0;font-weight:bold}h4{margin:1.33em 0;font-weight:bold}"
    "h5{font-size:.83em;margin:1.67em 0;font-weight:bold}h6{font-size:.67em;margin:2.33em 0;font-weight:bold}"
    "ul,ol,menu{padding-left:40px}ul{list-style-type:disc}ol{list-style-type:decimal}li ul,li ol{margin:0}dd{margin-left:40px}"
    "b,strong{font-weight:bold}i,em,cite,var,dfn,address{font-style:italic}u,ins{text-decoration:underline}s,strike,del{text-decoration:line-through}"
    "table{text-align:left}center table{margin-left:auto;margin-right:auto}a:link{color:#0b57d0;text-decoration:underline}small,sub,sup{font-size:.83em}big{font-size:1.17em}pre{white-space:pre}"
    "hr{border:1px solid #c4cbd2;margin:.5em 0}center{text-align:center}mark{background-color:#ff0}"
    "img,video,audio,canvas,iframe,input,button,select,textarea,object,embed,meter,progress{display:inline-block}"
    /* controles como no html.css do Chromium: fonte própria (não herdada), 13,333px */
    "pre,code,kbd,samp,tt,listing,xmp,plaintext{font-family:monospace;font-size:.8125em}pre code,pre kbd,pre samp,pre tt,code code{font-size:1em}"
    "input,select,textarea,button{font-family:sans-serif;font-size:13.333px;font-weight:normal;font-style:normal;color:#000;text-transform:none;text-indent:0;line-height:normal}"
    "input,textarea{border:1px solid #767676;border-radius:2px;padding:1px 2px;background-color:#fff}textarea{padding:2px}"
    "select{border:1px solid #767676;border-radius:2px;background-color:#fff;box-sizing:border-box}"
    "button,input[type=submit],input[type=button],input[type=reset],input[type=image]{border:1px solid #767676;border-radius:2px;padding:1px 6px;"
    "background-color:#efefef;text-align:center;box-sizing:border-box}"
    "input[type=checkbox],input[type=radio]{padding:0}input[type=checkbox]{margin:3px 3px 3px 4px}input[type=radio]{margin:3px 3px 0 5px;border-radius:50%}textarea{white-space:pre}summary{font-weight:bold}legend{padding:0 2px}fieldset{border:1px solid #c4cbd2;padding:4px 8px}";

/* ================================================================ cascata */

static void aplicar(motor_t *m, no_m *n, int prop, const char *v, const estilo_t *pai);

typedef struct { const decl_t *d; int espec, ordem; } achado_t;
static int comparar_achado(const achado_t *a, const achado_t *b);

/* D680: la tabla de propiedades personalizadas de un nodo (ver var_m_t). */
static const var_m_t *var_achar(const no_m *q, const char *nome, int tn, unsigned h)
{
    if (!q->n_vars) return NULL;
    unsigned msk = (unsigned)(q->cap_vars - 1);
    for (unsigned i = h & msk;; i = (i + 1) & msk) {
        const var_m_t *x = &q->vars[i];
        if (!x->nome) return NULL;
        if (x->h == h && x->tn == tn && !memcmp(x->nome, nome, (size_t)tn)) return x;
    }
}

/* Mete la declaración "--nombre:valor" de una regla casada; si el nombre ya está, gana la de más prioridad
 * en la cascada (!important, especificidad, orden), como al ordenar el resto de las declaraciones. */
static void var_por(motor_t *m, no_m *n, const decl_t *d, int espec, int ordem)
{
    if ((n->n_vars + 1) * 2 > n->cap_vars) {
        int nc = n->cap_vars ? n->cap_vars * 2 : 16;
        var_m_t *nv = m_novo(m, nc * (int)sizeof(var_m_t));
        if (!nv) return;
        for (int i = 0; i < n->cap_vars; i++) {
            if (!n->vars[i].nome) continue;
            unsigned j = n->vars[i].h & (unsigned)(nc - 1);
            while (nv[j].nome) j = (j + 1) & (unsigned)(nc - 1);
            nv[j] = n->vars[i];
        }
        n->vars = nv; n->cap_vars = nc;
    }
    const char *nome = d->valor;
    int tn = (int)tam_texto(nome);
    unsigned h = hash_n(nome, tn), msk = (unsigned)(n->cap_vars - 1);
    for (unsigned i = h & msk;; i = (i + 1) & msk) {
        var_m_t *x = &n->vars[i];
        if (!x->nome) {
            x->nome = nome; x->valor = nome + tn + 1; x->d = d; x->h = h; x->tn = tn; x->espec = espec; x->ordem = ordem;
            n->n_vars++;
            return;
        }
        if (x->h == h && x->tn == tn && !memcmp(x->nome, nome, (size_t)tn)) {
            achado_t novo = { d, espec, ordem }, velho = { (const decl_t *)x->d, x->espec, x->ordem };
            if (comparar_achado(&novo, &velho) >= 0) { x->valor = nome + tn + 1; x->d = d; x->espec = espec; x->ordem = ordem; }
            return;
        }
    }
}

static const char *subst_vars(motor_t *m, no_m *n, const char *v)
{
    const char *p = v;
    bool tem = false;
    for (; *p; p++) if (p[0] == 'v' && p[1] == 'a' && p[2] == 'r' && p[3] == '(') { tem = true; break; }
    if (!tem) return v;
    char buf[512]; int k = 0;
    for (int volta = 0; volta < 4; volta++) {
        k = 0;
        for (p = v; *p && k < 500;) {
            if (p[0] == 'v' && p[1] == 'a' && p[2] == 'r' && p[3] == '(') {
                const char *a = p + 4;
                while (eh_esp(*a)) a++;
                const char *b = a;
                while (*b && *b != ',' && *b != ')' && !eh_esp(*b)) b++;
                int prof = 1; const char *f = p + 4;
                while (*f && prof) { if (*f == '(') prof++; else if (*f == ')') prof--; f++; }
                const char *val = NULL;
                unsigned hv = hash_n(a, (int)(b - a));
                cont_var++;
                for (no_m *q = n; q && !val; q = q->pai) {
                    cont_var_pasos++;
                    const var_m_t *x = var_achar(q, a, (int)(b - a), hv);
                    if (x) val = x->valor;
                }
                if (val) {    /* --x: var(--x, ...) refere-se a si mesma: não vale, fica a reserva (D271) */
                    for (const char *z = val; *z; z++)
                        if (z[0] == 'v' && z[1] == 'a' && z[2] == 'r' && z[3] == '(') {
                            const char *w = z + 4;
                            while (eh_esp(*w)) w++;
                            if (!memcmp(w, a, (size_t)(b - a)) && (w[b - a] == ',' || w[b - a] == ')' || eh_esp(w[b - a]))) { val = NULL; break; }
                        }
                }
                if (!val) {   /* reserva: var(--x, reserva) */
                    const char *c = b;
                    while (eh_esp(*c)) c++;
                    if (*c == ',') {
                        c++;
                        int nn = (int)(f - 1 - c);
                        if (nn > 0 && k + nn < 500) { memcpy(buf + k, c, (size_t)nn); k += nn; }
                    }
                } else {
                    int nn = (int)tam_texto(val);
                    if (k + nn < 500) { memcpy(buf + k, val, (size_t)nn); k += nn; }
                }
                p = f;
                continue;
            }
            buf[k++] = *p++;
        }
        buf[k] = 0;
        v = m_dup(m, buf, k);
        bool mais = false;
        for (p = v; *p; p++) if (p[0] == 'v' && p[1] == 'a' && p[2] == 'r' && p[3] == '(') { mais = true; break; }
        if (!mais) break;
    }
    return v;
}

static int comparar_achado(const achado_t *a, const achado_t *b)
{
    int ia = a->d->importante, ib = b->d->importante;
    if (ia != ib) return ia - ib;
    if (a->espec != b->espec) return a->espec - b->espec;
    return a->ordem - b->ordem;
}

/* background-repeat: um ou dois valores (CSS Backgrounds 3, 3.4). */
static int rep_um(const char *p, int t)
{
    if (t == 6 && igual_n(p, "repeat", 6)) return 0;
    if (t == 9 && igual_n(p, "no-repeat", 9)) return 1;
    if (t == 5 && igual_n(p, "space", 5)) return 2;
    if (t == 5 && igual_n(p, "round", 5)) return 3;
    return -1;
}
static uint8_t ler_repeticao(const char *v, int nv)
{
    const char *p[2]; int t[2];
    int k = palavras(v, nv, p, t, 2);
    if (k >= 1 && t[0] == 8 && igual_n(p[0], "repeat-x", 8)) return 0 | 1 << 2;
    if (k >= 1 && t[0] == 8 && igual_n(p[0], "repeat-y", 8)) return 1 | 0 << 2;
    int x = k >= 1 ? rep_um(p[0], t[0]) : 0, y = k >= 2 ? rep_um(p[1], t[1]) : x;
    if (x < 0) x = 0;
    if (y < 0) y = x;
    return (uint8_t)(x | y << 2);
}
static bool eh_pos(const char *p, int t)
{
    if ((t == 4 && (igual_n(p, "left", 4))) || (t == 5 && igual_n(p, "right", 5)) || (t == 3 && igual_n(p, "top", 3)) ||
        (t == 6 && (igual_n(p, "bottom", 6) || igual_n(p, "center", 6)))) return true;
    medida_t md;
    return ler_medida_m(p, t, &md) && md.u != U_AUTO;
}
static bool eh_tam(const char *p, int t)
{
    if ((t == 4 && igual_n(p, "auto", 4)) || (t == 5 && igual_n(p, "cover", 5)) || (t == 7 && igual_n(p, "contain", 7))) return true;
    medida_t md;
    return ler_medida_m(p, t, &md);
}
/* Atalho background: a camada com a imagem dá posição / tamanho e repetição. */
static void fundo_atalho(motor_t *m, estilo_t *e, const char *v, int nv)
{
    e->bg_pos = e->bg_px = e->bg_py = e->bg_size = NULL; e->bg_rep = 0;
    /* camada: a primeira com url(); senão a última (a da cor) */
    const char *ini = v, *fim = v + nv, *c0 = v;
    int prof = 0; bool achou = false;
    for (const char *q = v; q <= v + nv; q++) {
        if (q < v + nv && *q == '(') prof++;
        else if (q < v + nv && *q == ')') prof--;
        else if (q == v + nv || (*q == ',' && !prof)) {
            bool tem = false;
            for (const char *r = c0; r + 4 <= q; r++) if (igual_n(r, "url(", 4)) { tem = true; break; }
            if (tem && !achou) { ini = c0; fim = q; achou = true; }
            if (!achou) { ini = c0; fim = q; }
            c0 = q + 1;
        }
    }
    if (achou && c0 > v && fim < v + nv) {      /* D271: várias camadas: a cor é a da última */
        const char *u0 = v + nv;
        int pr2 = 0;
        while (u0 > v) { char ch = u0[-1]; if (ch == ')') pr2++; else if (ch == '(') pr2--; else if (ch == ',' && !pr2) break; u0--; }
        const char *pp[6]; int tt[6];
        int kk = palavras(u0, (int)(v + nv - u0), pp, tt, 6);
        uint32_t cc;
        for (int i = 0; i < kk; i++) if (!igual_n(pp[i], "url(", 4) && !strstr_m(pp[i], "gradient(") && ler_cor(pp[i], tt[i], &cc, e->cor)) e->fundo = cc;
    }
    char pos[96] = "", tam[64] = "";
    const char *rp[2]; int rt[2], nr = 0;
    bool barra = false;
    const char *q = ini;
    while (q < fim) {
        while (q < fim && (*q == ' ' || *q == '\t' || *q == '\n')) q++;
        if (q >= fim) break;
        if (*q == '/') { barra = true; q++; continue; }
        const char *a = q; int pr = 0;
        while (q < fim && (pr || (*q != ' ' && *q != '\t' && *q != '\n' && *q != '/'))) { if (*q == '(') pr++; else if (*q == ')') pr--; q++; }
        int t = (int)(q - a);
        if (rep_um(a, t) >= 0 || (t == 8 && (igual_n(a, "repeat-x", 8) || igual_n(a, "repeat-y", 8)))) { if (nr < 2) { rp[nr] = a; rt[nr] = t; nr++; } continue; }
        if (barra && eh_tam(a, t)) {
            if ((int)tam_texto(tam) + t + 2 < (int)sizeof tam) { if (tam[0]) junta_texto(tam, " ", sizeof tam); int k = (int)tam_texto(tam); memcpy(tam + k, a, (size_t)t); tam[k + t] = 0; }
            continue;
        }
        barra = false;
        if (eh_pos(a, t) && (int)tam_texto(pos) + t + 2 < (int)sizeof pos) { if (pos[0]) junta_texto(pos, " ", sizeof pos); int k = (int)tam_texto(pos); memcpy(pos + k, a, (size_t)t); pos[k + t] = 0; }
    }
    if (pos[0]) e->bg_pos = m_dup(m, pos, (int)tam_texto(pos));
    if (tam[0]) e->bg_size = m_dup(m, tam, (int)tam_texto(tam));
    if (nr) {
        char r[24] = ""; int k = 0;
        for (int i = 0; i < nr && k + rt[i] + 2 < (int)sizeof r; i++) { if (k) r[k++] = ' '; memcpy(r + k, rp[i], (size_t)rt[i]); k += rt[i]; }
        r[k] = 0;
        e->bg_rep = ler_repeticao(r, k);
    }
}

static void estilo_inicial(estilo_t *e, const estilo_t *pai)
{
    memset(e, 0, sizeof *e);
    e->display = D_INLINE;
    e->larg.u = e->alt.u = U_AUTO; e->min_l.u = e->min_a.u = U_PX; e->max_l.u = e->max_a.u = U_NONE; e->base.u = U_AUTO;
    for (int i = 0; i < 4; i++) { e->marg[i].u = U_PX; e->pad[i].u = U_PX; e->pos[i].u = U_AUTO; }
    e->encolhe = 100;
    e->vao_l.u = e->vao_c.u = U_PX;
    e->g_span = 1; e->g_lspan = 1; e->opac = 255;
    e->dir = 0;
    e->recuo.u = U_PX; e->lin_auto.u = U_AUTO; e->contorno_sem = 1;
    if (pai) {
        e->cor = pai->cor; e->tam = pai->tam; e->peso = pai->peso; e->italico = pai->italico; e->alinha = pai->alinha;
        e->branco = pai->branco; e->lista = pai->lista; e->visivel = pai->visivel; e->linha = pai->linha; e->maiusc = pai->maiusc;
        e->sublinha = pai->sublinha; e->risca = pai->risca; e->fam = pai->fam;
        e->pesonum = pai->pesonum; e->largura = pai->largura; e->fvs = pai->fvs; e->ls64 = pai->ls64; e->generica = pai->generica; e->esp_cel = pai->esp_cel; e->colapsa = pai->colapsa;
        e->svg_fill = pai->svg_fill; e->svg_stroke = pai->svg_stroke; e->svg_sw = pai->svg_sw;
        e->sombra_txt = pai->sombra_txt; e->recuo = pai->recuo; e->esp_pal = pai->esp_pal; e->parte = pai->parte;
        e->cor_deco = pai->cor_deco; e->tem_cor_deco = pai->tem_cor_deco;
    } else { e->cor = 0x000000; e->tam = (int16_t)ZBASE; e->linha.u = U_AUTO; e->fam = -1; e->pesonum = 400; e->largura = 1000; e->generica = 1; }   /* padrão do Chrome: serif */
}

static int px_de(const medida_t *m, int tam)
{
    switch (m->u) {
    case U_PX: return m->v;
    case U_EM: return m->v * tam / 100;
    case U_REM: return m->v * rem_px / 100;
    default: return 0;
    }
}

static void quatro(const char *v, medida_t *o, int tam)
{
    const char *p[4]; int t[4];
    int k = palavras(v, (int)tam_texto(v), p, t, 4);
    medida_t x[4];
    for (int i = 0; i < k; i++) if (!ler_medida_m(p[i], t[i], &x[i])) return;
    if (!k) return;
    if (k == 1) x[1] = x[2] = x[3] = x[0];
    else if (k == 2) { x[2] = x[0]; x[3] = x[1]; }
    else if (k == 3) x[3] = x[1];
    for (int i = 0; i < 4; i++) {
        o[i] = x[i];
        if (o[i].u == U_EM || o[i].u == U_REM) { o[i].v = px_de(&o[i], tam); o[i].u = U_PX; }
    }
}

static int largura_borda(const char *p, int t, int tam)
{
    if (t == 4 && igual_n(p, "thin", 4)) return ZPX(1) ? ZPX(1) : 1;
    if (t == 6 && igual_n(p, "medium", 6)) return ZPX(3) ? ZPX(3) : 1;
    if (t == 5 && igual_n(p, "thick", 5)) return ZPX(5) ? ZPX(5) : 1;
    medida_t md;
    if (ler_medida_m(p, t, &md) && (md.u == U_PX || md.u == U_EM || md.u == U_REM)) {
        int w = px_de(&md, tam);
        int u; if (w == 0 && num100(p, t, &u) > 0) w = 1;   /* con zoom pequeño un borde con grosor sigue viéndose */
        return w;
    }
    return -1;
}

/* El estilo de un borde: 0 sólido, 1 dashed, 2 dotted, 3 double; -1 si la palabra no es un estilo "visible" (D489). */
static int estilo_de_borda(const char *p, int t)
{
    if (t == 5 && igual_n(p, "solid", 5)) return 0;
    if (t == 6 && igual_n(p, "dashed", 6)) return 1;
    if (t == 6 && igual_n(p, "dotted", 6)) return 2;
    if (t == 6 && igual_n(p, "double", 6)) return 3;
    if ((t == 6 && (igual_n(p, "groove", 6) || igual_n(p, "outset", 6))) || (t == 5 && (igual_n(p, "ridge", 5) || igual_n(p, "inset", 5)))) return 0;
    return -1;
}

static void borda_lado(estilo_t *e, int lado, const char *v)
{
    const char *p[4]; int t[4];
    int k = palavras(v, (int)tam_texto(v), p, t, 4);
    int w = -1; uint32_t c = 0xFF000000u | e->cor; bool nenhuma = false, tem_estilo = false;
    int est = 0;
    for (int i = 0; i < k; i++) {
        int x = largura_borda(p[i], t[i], e->tam);
        uint32_t cc;
        if (x >= 0) w = x;
        else if ((t[i] == 4 && igual_n(p[i], "none", 4)) || (t[i] == 6 && igual_n(p[i], "hidden", 6))) nenhuma = true;
        else if (ler_cor(p[i], t[i], &cc, e->cor)) c = cc ? cc : 1;   /* 1 = transparente */
        else { tem_estilo = true; int q = estilo_de_borda(p[i], t[i]); if (q > 0) est = q; }
    }
    if (k == 1 && t[0] == 1 && p[0][0] == '0') w = 0;
    for (int l = 0; l < 4; l++) {
        if (lado >= 0 && l != lado) continue;
        if (nenhuma) { e->borda[l] = 0; continue; }
        e->borda[l] = (int16_t)(w >= 0 ? w : (tem_estilo ? ZPX(3) : e->borda[l]));
        e->cor_borda[l] = c;
        e->bst[l] = (uint8_t)est;
    }
}

static uint8_t ler_display(const char *v)
{
    static const struct { const char *n; uint8_t d; } t[] = {
        {"none",D_NONE},{"block",D_BLOCK},{"inline",D_INLINE},{"inline-block",D_IBLOCK},{"flex",D_FLEX},{"inline-flex",D_IFLEX},
        {"grid",D_GRID},{"inline-grid",D_GRID},{"table",D_TABLE},{"inline-table",D_TABLE},{"table-row",D_ROW},{"table-cell",D_CELL},
        {"list-item",D_LIST},{"contents",D_CONTENTS},{"table-row-group",D_ROWGROUP},{"table-header-group",D_ROWGROUP},
        {"table-footer-group",D_ROWGROUP},{"table-caption",D_CAPTION},{"flow-root",D_BLOCK},{"-webkit-box",D_BLOCK},{"-webkit-inline-box",D_IBLOCK},
        {"block flex",D_FLEX},{"inline flex",D_IFLEX},{"block grid",D_GRID},{"inline-list-item",D_INLINE},{"ruby",D_INLINE},{"table-column",D_NONE},{"table-column-group",D_NONE},
    };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) if (igual(v, t[i].n)) return t[i].d;
    return 255;
}

/* font-family: primeira família da lista que veio de @font-face; -1 se nenhuma.
 * Serve também para o atalho font (a família é a última palavra do primeiro item). */
/* Família genérica de uma lista de font-family: a primeira genérica ou conhecida;
 * nomes desconhecidos caem em sans-serif (como o fontconfig faz no Linux). */
static int generica_de(const char *v)
{
    static const char *const serif[] = { "serif", "times", "times new roman", "georgia", "cambria", "garamond", "palatino", "palatino linotype",
        "book antiqua", "baskerville", "noto serif", "dejavu serif", "liberation serif", "ui-serif", "constantia", "pt serif", "merriweather", "lora" };
    static const char *const mono[] = { "monospace", "courier", "courier new", "consolas", "menlo", "monaco", "lucida console", "source code pro",
        "sf mono", "sfmono-regular", "dejavu sans mono", "liberation mono", "ui-monospace", "roboto mono", "fira code", "fira mono", "jetbrains mono", "ubuntu mono", "andale mono" };
    const char *p = v;
    while (*p) {
        const char *f = p; int prof = 0;
        while (*f && (*f != ',' || prof)) { if (*f == '(') prof++; else if (*f == ')') prof--; f++; }
        const char *a = p, *b = f;
        while (a < b && (eh_esp(*a) || *a == '"' || *a == '\'')) a++;
        while (b > a && (eh_esp(b[-1]) || b[-1] == '"' || b[-1] == '\'')) b--;
        int n = (int)(b - a);
        for (unsigned i = 0; i < sizeof serif / sizeof serif[0]; i++) if ((int)tam_texto(serif[i]) == n && igual_n(a, serif[i], n)) return 1;
        for (unsigned i = 0; i < sizeof mono / sizeof mono[0]; i++) if ((int)tam_texto(mono[i]) == n && igual_n(a, mono[i], n)) return 2;
        if (n == 10 && igual_n(a, "sans-serif", 10)) return 0;
        p = *f ? f + 1 : f;
    }
    return 0;
}

static int achar_familia(motor_t *m, const char *v)
{
    if (!m || !m->n_fams) return -2;
    const char *p = v;
    while (*p) {
        const char *f = p; while (*f && *f != ',') f++;
        const char *a = p, *b = f;
        const char *q = a; while (q < b && *q != '"' && *q != '\'') q++;
        if (q < b) { char c = *q; a = q + 1; b = a; while (b < f && *b != c) b++; }
        else {
            while (a < b && eh_esp(*a)) a++;
            while (b > a && eh_esp(b[-1])) b--;
            const char *u = b; while (u > a && !eh_esp(u[-1])) u--;   /* última palavra */
            if (p == v) a = u;
        }
        for (int i = 0; i < m->n_fams; i++) {
            int k = (int)tam_texto(m->fams[i]);
            if (k == (int)(b - a) && igual_n(a, m->fams[i], k)) return i;
        }
        p = *f ? f + 1 : f;
    }
    return -1;
}

/* font-weight numérico (CSS Fonts 4): normal 400, bold 700, bolder/lighter pela tabela do pai */
static int ler_peso_de(const char *v, int pai)
{
    if (igual(v, "normal")) return 400;
    if (igual(v, "bold")) return 700;
    if (igual(v, "bolder")) return pai < 350 ? 400 : pai < 550 ? 700 : pai < 900 ? 900 : pai;
    if (igual(v, "lighter")) return pai < 100 ? pai : pai < 550 ? 100 : pai < 750 ? 400 : 700;
    int u; int x = num100(v, (int)tam_texto(v), &u);
    if (u && x >= 100 && x <= 100000) return x / 100;
    return -1;
}
static int ler_peso(const char *v) { int w = ler_peso_de(v, 400); return w < 0 ? -1 : w >= 600; }
/* font-stretch: palavra-chave ou porcentagem, em décimos de % */
static int ler_largura(const char *v)
{
    static const struct { const char *n; int l; } kw[] = { {"ultra-condensed",500},{"extra-condensed",625},{"condensed",750},{"semi-condensed",875},
        {"normal",1000},{"semi-expanded",1125},{"expanded",1250},{"extra-expanded",1500},{"ultra-expanded",2000} };
    for (unsigned i = 0; i < sizeof kw / sizeof kw[0]; i++) if (igual(v, kw[i].n)) return kw[i].l;
    int u; int x = num100(v, (int)tam_texto(v), &u);
    if (u && strstr_m(v, "%") && x > 0) return x / 10;
    return -1;
}

static void tamanho_fonte(estilo_t *e, const char *v, const estilo_t *pai)
{
    int pt = pai ? pai->tam : ZBASE;
    static const struct { const char *n; int t; } kw[] = { {"xx-small",9},{"x-small",10},{"small",13},{"medium",16},{"large",18},{"x-large",24},{"xx-large",32},{"xxx-large",48} };
    for (unsigned i = 0; i < sizeof kw / sizeof kw[0]; i++) if (igual(v, kw[i].n)) { e->tam = (int16_t)ZPX(kw[i].t); return; }
    if (igual(v, "smaller")) { e->tam = (int16_t)(pt * 5 / 6); return; }
    if (igual(v, "larger")) { e->tam = (int16_t)(pt * 6 / 5); return; }
    medida_t md;
    if (!ler_medida_m(v, (int)tam_texto(v), &md)) return;
    int t = md.u == U_PX ? md.v : md.u == U_EM ? md.v * pt / 100 : md.u == U_REM ? md.v * rem_px / 100 : md.u == U_PCT ? md.v * pt / 10000 :
            md.u == U_VW ? md.v * 1024 / 10000 : (md.u == U_FR ? 16 : pt);
    if (md.u == U_VW) t = t * zoom_pct / 100;
    if (t < ZPX(6) && !(t == 0 && md.u != U_FR)) t = ZPX(6);   /* font-size: 0 é de propósito (tira os espaços entre caixas em linha) */
    if (t > ZPX(96)) t = ZPX(96);
    e->tam = (int16_t)t;
}

static void trilhas(estilo_t *e, const char *v)
{
    e->n_col = 0;
    e->col_rep_auto = 0;
    const char *p[24]; int t[24];
    int k = palavras(v, (int)tam_texto(v), p, t, 24);
    for (int i = 0; i < k && e->n_col < MAX_TRILHAS; i++) {
        if (t[i] > 7 && igual_n(p[i], "repeat(", 7)) {
            const char *q = p[i] + 7; int nq = t[i] - 8;
            const char *r[8]; int tr[8];
            int nr = palavras(q, nq, r, tr, 8);
            if (nr < 2) continue;
            int vezes = 0;
            if (tr[0] >= 8 && (igual_n(r[0], "auto-fill", 9) || igual_n(r[0], "auto-fit", 8))) { vezes = igual_n(r[0], "auto-fit", 8) ? -2 : -1; }
            else { int u; vezes = num100(r[0], tr[0], &u) / 100; }
            medida_t md;
            const char *alvo = r[1]; int ta = tr[1];
            if (ta > 7 && igual_n(alvo, "minmax(", 7)) {
                /* auto-fill: o mínimo dá a contagem; repetição fixa: o máximo (fr) dá o tamanho */
                const char *z[2]; int tz[2]; int nz = palavras(alvo + 7, ta - 8, z, tz, 2);
                if (nz == 2) {
                    medida_t mx;
                    bool fr_max = ler_medida_m(z[1], tz[1], &mx) && mx.u == U_FR;
                    if (vezes < 0 || !fr_max) { alvo = z[0]; ta = tz[0]; } else { alvo = z[1]; ta = tz[1]; }
                }
            }
            if (!ler_medida_m(alvo, ta, &md)) md.u = U_FR, md.v = 100;
            if (vezes < 0) { e->col_rep_auto = (uint8_t)-vezes; e->col[e->n_col++] = md; continue; }     /* 1 auto-fill, 2 auto-fit */
            for (int z = 0; z < vezes && e->n_col < MAX_TRILHAS; z++) e->col[e->n_col++] = md;
            continue;
        }
        medida_t md;
        const char *alvo = p[i]; int ta = t[i];
        if (ta > 7 && igual_n(alvo, "minmax(", 7)) { const char *z[2]; int tz[2]; int nz = palavras(alvo + 7, ta - 8, z, tz, 2); if (nz == 2) { alvo = z[1]; ta = tz[1]; } }
        if (alvo[0] == '[') continue;   /* nomes de linha */
        if (ler_medida_m(alvo, ta, &md)) e->col[e->n_col++] = md;
    }
}

static void coluna_grid(estilo_t *e, const char *v0)
{
    /* "span 2", "1 / 3", "1 / -1", "2", "1/span 18" */
    char v[96]; int kk = 0;
    for (const char *q = v0; *q && kk < 90; q++) { if (*q == '/') { v[kk++] = ' '; v[kk++] = '/'; v[kk++] = ' '; } else v[kk++] = *q; }
    v[kk] = 0;
    const char *p[6]; int t[6];
    int k = palavras(v, (int)tam_texto(v), p, t, 6);
    int ini = 0, fim = 0, span = 1, u;
    int i = 0;
    if (i < k && t[i] == 4 && igual_n(p[i], "span", 4) && i + 1 < k) { span = num100(p[i + 1], t[i + 1], &u) / 100; i += 2; }
    else if (i < k) { ini = num100(p[i], t[i], &u) / 100; if (!u) ini = 0; i++; }
    if (i < k && p[i][0] == '/') {
        i++;
        if (i < k && t[i] == 4 && igual_n(p[i], "span", 4) && i + 1 < k) span = num100(p[i + 1], t[i + 1], &u) / 100;
        else if (i < k) { fim = num100(p[i], t[i], &u) / 100; if (!u) fim = 0; }
    }
    e->g_ini = (int8_t)ini;
    if (fim == -1) e->g_span = -1;
    else if (fim > ini && ini > 0) e->g_span = (int8_t)(fim - ini);
    else e->g_span = (int8_t)(span < 1 ? 1 : span > MAX_TRILHAS ? MAX_TRILHAS : span);
}

/* ========================================================== transições CSS
 * A propriedade transition: quando o valor calculado de uma propriedade
 * muda, o valor novo é interpolado durante o tempo indicado, em vez de
 * saltar. O motor não tem relógio: quem chama motor_tick dá o instante, como
 * nas animações (melhoria 085, decisão D153).
 *
 * Aqui fica só a leitura da declaração; a máquina que interpola e que avisa
 * quando a página precisa de ser repintada está depois das animações. */

/* "transition: all" cobre estas propriedades (as que se podem interpolar). */
#define PR_TODAS 200

/* O tipo do valor de cada propriedade que se pode interpolar. */
enum { TV_NADA, TV_COR, TV_COR4, TV_NUM, TV_MED, TV_MED4 };

static int trans_tipo(int prop)
{
    switch (prop) {
    case PR_COLOR: case PR_BGCOLOR: return TV_COR;
    case PR_BCOLOR: return TV_COR4;
    case PR_BTC: case PR_BRC: case PR_BBC: case PR_BLC: return TV_COR;
    case PR_OPACITY: return TV_NUM;
    case PR_WIDTH: case PR_HEIGHT: return TV_MED;
    case PR_MARGIN: case PR_PADDING: return TV_MED4;
    case PR_MT: case PR_MR: case PR_MB: case PR_ML:
    case PR_PT: case PR_PR: case PR_PB: case PR_PL: return TV_MED;
    }
    return TV_NADA;
}

/* O nome de uma propriedade na transition ("all", ou uma que se possa
 * interpolar). Devolve -1 se não der para transicionar. */
static int trans_prop_nome(const char *w, int n)
{
    if (n == 3 && igual_n(w, "all", 3)) return PR_TODAS;
    int p = achar_prop(w, n);
    if (p == PR_NADA || trans_tipo(p) == TV_NADA) return -1;
    return p;
}

/* "300ms" -> 300, "0.3s" -> 300 (ms). */
static int tempo_em_ms(const char *w, int n)
{
    int u; int x = num100(w, n, &u);
    if (!u) return 0;
    if (u < n && (w[u] == 'm' || w[u] == 'M')) return x / 100;
    if (u < n && (w[u] == 's' || w[u] == 'S')) return x * 10;
    return x / 100;
}

/* A palavra é um tempo? ("300ms", "0.3s"; tem de começar por número) */
static bool eh_tempo(const char *w, int n)
{
    if (!n) return false;
    if (!eh_dig(w[0]) && w[0] != '.' && w[0] != '+' && w[0] != '-') return false;
    int u; num100(w, n, &u);
    if (!u || u >= n) return false;
    return w[u] == 's' || w[u] == 'S' || w[u] == 'm' || w[u] == 'M';
}

/* As curvas de aceleração (as cubic-bezier do CSS). */
enum { CV_LINEAR, CV_EASE, CV_EASE_IN, CV_EASE_OUT, CV_EASE_INOUT, CV_N };

static int curva_de(const char *w, int n)
{
    if (n == 6 && igual_n(w, "linear", 6)) return CV_LINEAR;
    if (n == 12 && igual_n(w, "ease-in-out", 12)) return CV_EASE_INOUT;
    if (n == 8 && igual_n(w, "ease-in", 8)) return CV_EASE_IN;
    if (n == 8 && igual_n(w, "ease-out", 8)) return CV_EASE_OUT;
    if (n == 4 && igual_n(w, "ease", 4)) return CV_EASE;
    if (n == 10 && igual_n(w, "step-start", 10)) return CV_LINEAR;
    if (n == 8 && igual_n(w, "step-end", 8)) return CV_LINEAR;
    return -1;
}

/* As listas das formas longas: transition-property, transition-duration,
 * transition-delay e transition-timing-function. Cada item da lista é a
 * entrada número i da declaração; se a lista for mais curta que a
 * declaração, os valores repetem (como no CSS). */
static void trans_lista_prop(no_m *n, const char *v, int nv)
{
    estilo_t *e = &n->e;
    const char *p = v, *f = v + nv;
    int i = 0;
    while (p < f && i < TRANS_MAX) {
        while (p < f && (eh_esp(*p) || *p == ',')) p++;
        if (p >= f) break;
        const char *ini = p;
        while (p < f && *p != ',') p++;
        int nn = (int)(p - ini);
        while (nn && eh_esp(ini[nn - 1])) nn--;
        if (nn == 4 && igual_n(ini, "none", 4)) {
            /* "none": sem transição (a entrada fica vazia) */
            e->n_tr = 1;
            e->tr[0].prop = PR_NADA;
            return;
        }
        int prop = trans_prop_nome(ini, nn);
        if (prop >= 0) e->tr[i].prop = (uint8_t)prop;
        i++;
    }
    if (i > 0) {
        /* a lista de propriedades substitui a anterior (como no CSS) */
        for (int k = i; k < e->n_tr && k < TRANS_MAX; k++) e->tr[k].prop = PR_NADA;
        e->n_tr = (uint8_t)i;
    }
}

static void trans_lista_tempo(no_m *n, const char *v, int nv, bool atraso)
{
    estilo_t *e = &n->e;
    int ms[TRANS_MAX], nm = 0;
    const char *p = v, *f = v + nv;
    while (p < f && nm < TRANS_MAX) {
        while (p < f && (eh_esp(*p) || *p == ',')) p++;
        if (p >= f) break;
        const char *ini = p;
        while (p < f && *p != ',') p++;
        int nn = (int)(p - ini);
        while (nn && eh_esp(ini[nn - 1])) nn--;
        ms[nm++] = tempo_em_ms(ini, nn);
    }
    if (!nm) return;
    if (!e->n_tr) { e->n_tr = 1; e->tr[0].prop = PR_TODAS; }
    for (int i = 0; i < TRANS_MAX; i++) {
        int x = ms[i % nm];
        if (x > 60000) x = 60000;
        if (x < -30000) x = -30000;
        if (atraso) e->tr[i].delay = (int16_t)x;
        else e->tr[i].dur = (uint16_t)(x < 0 ? 0 : x);
    }
}

static void trans_lista_curva(no_m *n, const char *v, int nv)
{
    estilo_t *e = &n->e;
    int cv[TRANS_MAX], nm = 0;
    const char *p = v, *f = v + nv;
    while (p < f && nm < TRANS_MAX) {
        while (p < f && (eh_esp(*p) || *p == ',')) p++;
        if (p >= f) break;
        const char *ini = p;
        while (p < f && *p != ',') p++;
        int nn = (int)(p - ini);
        while (nn && eh_esp(ini[nn - 1])) nn--;
        int c = curva_de(ini, nn);
        if (c < 0) c = CV_EASE;
        cv[nm++] = c;
    }
    if (!nm) return;
    if (!e->n_tr) { e->n_tr = 1; e->tr[0].prop = PR_TODAS; }
    for (int i = 0; i < TRANS_MAX; i++) e->tr[i].ease = (uint8_t)cv[i % nm];
}

/* transition: <prop> <tempo> [curva] [atraso], ... */
static void trans_atalho(motor_t *m, no_m *n, const char *v, int nv)
{
    estilo_t *e = &n->e;
    e->n_tr = 0;
    const char *p = v, *f = v + nv;
    while (p < f && e->n_tr < TRANS_MAX) {
        while (p < f && (eh_esp(*p) || *p == ',')) p++;
        if (p >= f) break;
        const char *ini = p;
        while (p < f && *p != ',') p++;
        int nn = (int)(p - ini);
        const char *w[8]; int t[8];
        int k = palavras(ini, nn, w, t, 8);
        int prop = -1, curva = CV_EASE, dur = 0, atraso = 0, ntempo = 0;
        bool nenhum = false;
        for (int i = 0; i < k; i++) {
            if (t[i] == 4 && igual_n(w[i], "none", 4)) { nenhum = true; break; }
            int pr = trans_prop_nome(w[i], t[i]);
            if (pr >= 0) { if (prop < 0) prop = pr; continue; }
            int cv = curva_de(w[i], t[i]);
            if (cv >= 0) { curva = cv; continue; }
            if (eh_tempo(w[i], t[i])) {
                int ms = tempo_em_ms(w[i], t[i]);
                if (ntempo == 0) dur = ms;
                else if (ntempo == 1) atraso = ms;
                ntempo++;
            }
        }
        if (nenhum) prop = PR_NADA;           /* sem transição */
        else if (prop < 0) prop = PR_TODAS;   /* "transition: 1s" = tudo */
        if (dur > 60000) dur = 60000;
        if (dur < 0) dur = 0;
        if (atraso > 30000) atraso = 30000;
        if (atraso < -30000) atraso = -30000;
        e->tr[e->n_tr].prop = (uint8_t)prop;
        e->tr[e->n_tr].ease = (uint8_t)curva;
        e->tr[e->n_tr].dur = (uint16_t)dur;
        e->tr[e->n_tr].delay = (int16_t)atraso;
        e->n_tr++;
    }
}

static void aplicar(motor_t *m, no_m *n, int prop, const char *v0, const estilo_t *pai)
{
    estilo_t *e = &n->e;
    const char *v = subst_vars(m, n, v0);
    int nv = (int)tam_texto(v);
    cc_tam = prop == PR_FSIZE && pai ? pai->tam : e->tam; cc_vw = m->vw > 0 ? m->vw : 1024; cc_vh = m->vh > 0 ? m->vh : 768;
    cc_ch = e->generica == 2 ? 60 : 50;      /* 1ch: o avanço do «0» (0,6 em nas monoespaçadas) */
    if (nv == 7 && igual_n(v, "inherit", 7)) {
        if (!pai) return;
        switch (prop) {
        case PR_COLOR: e->cor = pai->cor; break;
        case PR_DISPLAY: e->display = pai->display; break;
        case PR_BGCOLOR: case PR_BG: e->fundo = pai->fundo; break;
        case PR_FSIZE: e->tam = pai->tam; break;
        case PR_WIDTH: e->larg = pai->larg; break;
        case PR_HEIGHT: e->alt = pai->alt; break;
        default: break;
        }
        return;
    }
    if ((nv == 7 && igual_n(v, "initial", 7)) || (nv == 5 && igual_n(v, "unset", 5)) || (nv == 6 && igual_n(v, "revert", 6))) {
        if (prop == PR_COLOR && pai) e->cor = pai->cor;
        return;
    }
    medida_t md;
    uint32_t c;
    const char *p[6]; int t[6];
    switch (prop) {
    case PR_DISPLAY: { uint8_t d = ler_display(v); if (d != 255) e->display = d; break; }
    case PR_POSITION:
        e->position = igual(v, "relative") ? P_RELATIVE : igual(v, "absolute") ? P_ABSOLUTE : igual(v, "fixed") ? P_FIXED : igual(v, "sticky") ? P_STICKY : P_STATIC;
        break;
    case PR_FLOAT: e->flutua = igual(v, "left") ? 1 : igual(v, "right") ? 2 : 0; break;
    case PR_CLEAR: e->limpa = igual(v, "left") ? 1 : igual(v, "right") ? 2 : igual(v, "both") ? 3 : 0; break;
    case PR_WIDTH: e->css_larg = 1; if (ler_medida_m(v, nv, &md)) e->larg = md; break;
    case PR_HEIGHT: e->css_alt = 1; if (ler_medida_m(v, nv, &md)) e->alt = md; break;
    case PR_MINW: if (ler_medida_m(v, nv, &md)) e->min_l = md; break;
    case PR_MAXW: if (ler_medida_m(v, nv, &md)) e->max_l = md; break;
    case PR_MINH: if (ler_medida_m(v, nv, &md)) e->min_a = md; break;
    case PR_MAXH: if (ler_medida_m(v, nv, &md)) e->max_a = md; break;
    case PR_MARGIN: quatro(v, e->marg, e->tam); break;
    case PR_MT: case PR_MR: case PR_MB: case PR_ML:
        if (ler_medida_m(v, nv, &md)) { if (md.u == U_EM || md.u == U_REM) { md.v = px_de(&md, e->tam); md.u = U_PX; } e->marg[prop - PR_MT] = md; }
        break;
    case PR_PADDING: quatro(v, e->pad, e->tam); break;
    case PR_PT: case PR_PR: case PR_PB: case PR_PL:
        if (ler_medida_m(v, nv, &md)) { if (md.u == U_EM || md.u == U_REM) { md.v = px_de(&md, e->tam); md.u = U_PX; } e->pad[prop - PR_PT] = md; }
        break;
    case PR_INSET: quatro(v, e->pos, e->tam); break;
    case PR_TOP: case PR_RIGHT: case PR_BOTTOM: case PR_LEFT:
        if (ler_medida_m(v, nv, &md)) { if (md.u == U_EM || md.u == U_REM) { md.v = px_de(&md, e->tam); md.u = U_PX; } e->pos[prop - PR_TOP] = md; }
        break;
    case PR_BORDER: borda_lado(e, -1, v); break;
    case PR_BT: case PR_BR: case PR_BB: case PR_BL: borda_lado(e, prop - PR_BT, v); break;
    case PR_BWIDTH: {
        int k = palavras(v, nv, p, t, 4), w[4];
        for (int i = 0; i < k; i++) { w[i] = largura_borda(p[i], t[i], e->tam); if (w[i] < 0) return; }
        if (!k) break;
        if (k == 1) w[1] = w[2] = w[3] = w[0]; else if (k == 2) { w[2] = w[0]; w[3] = w[1]; } else if (k == 3) w[3] = w[1];
        for (int i = 0; i < 4; i++) e->borda[i] = (int16_t)w[i];
        break;
    }
    case PR_BTW: case PR_BRW: case PR_BBW: case PR_BLW: { int w = largura_borda(v, nv, e->tam); if (w >= 0) e->borda[prop - PR_BTW] = (int16_t)w; break; }
    case PR_BCOLOR: {
        int k = palavras(v, nv, p, t, 4); uint32_t cc[4];
        for (int i = 0; i < k; i++) { if (!ler_cor(p[i], t[i], &cc[i], e->cor)) return; if (!cc[i]) cc[i] = 1; }
        if (!k) break;
        if (k == 1) cc[1] = cc[2] = cc[3] = cc[0]; else if (k == 2) { cc[2] = cc[0]; cc[3] = cc[1]; } else if (k == 3) cc[3] = cc[1];
        for (int i = 0; i < 4; i++) e->cor_borda[i] = cc[i];
        break;
    }
    case PR_BTC: case PR_BRC: case PR_BBC: case PR_BLC: if (ler_cor(v, nv, &c, e->cor)) e->cor_borda[prop - PR_BTC] = c ? c : 1; break;
    case PR_BSTYLE: {
        int kk = palavras(v, nv, p, t, 4);
        for (int i = 0; i < 4; i++) {      /* 1 valor: los cuatro; 2: cima/baixo y lados; 3: cima, lados, baixo; 4: en orden */
            int q = kk == 1 ? 0 : kk == 2 ? (i & 1) : kk == 3 ? (i == 3 ? 1 : i) : i;
            if (q >= kk) q = 0;
            if (kk && ((t[q] == 4 && igual_n(p[q], "none", 4)) || (t[q] == 6 && igual_n(p[q], "hidden", 6)))) { e->borda[i] = 0; continue; }
            int est = kk ? estilo_de_borda(p[q], t[q]) : 0;
            e->bst[i] = (uint8_t)(est > 0 ? est : 0);
            if (!e->borda[i] && !e->cor_borda[i]) { e->borda[i] = (int16_t)ZPX(3); e->cor_borda[i] = 0xFF000000u | e->cor; }
        }
        break;
    }
    case PR_RADIUS: if (ler_medida_m(v, palavras(v, nv, p, t, 1) ? t[0] : nv, &md)) e->raio = (int16_t)(md.u == U_PCT ? (md.v >= 5000 ? 999 : md.v / 10) : px_de(&md, e->tam)); break;
    case PR_COLOR: if (ler_cor(v, nv, &c, e->cor)) e->cor = c & 0xFFFFFF; break;
    case PR_BGCOLOR: if (ler_cor(v, nv, &c, e->cor)) e->fundo = (c >> 24) >= 0x40 ? c : 0; break;
    case PR_BGPOS: e->bg_pos = m_dup(m, v, nv); e->bg_px = e->bg_py = NULL; break;
    case PR_BGPOSX: e->bg_px = m_dup(m, v, nv); break;
    case PR_BGPOSY: e->bg_py = m_dup(m, v, nv); break;
    case PR_BGREP: e->bg_rep = ler_repeticao(v, nv); break;
    case PR_BGIMAGE: case PR_BGSIZE:
        if (prop == PR_BGSIZE) { e->bg_size = m_dup(m, v, nv); break; }
        /* fallthrough */
    case PR_BG: {
        {
            int un; const char *u = ler_url(v, &un);
            if (u) e->bg_url = m_dup(m, u, un);
            else if (prop == PR_BG || strstr_m(v, "none")) e->bg_url = NULL;   /* o atalho volta tudo ao inicial */
            if (prop == PR_BG) fundo_atalho(m, e, v, nv);
            if (prop == PR_BGIMAGE) break;
        }
        if (nv == 4 && igual_n(v, "none", 4)) { e->fundo = 0; break; }
        int k = palavras(v, nv, p, t, 6);
        for (int i = 0; i < k; i++) if (ler_cor(p[i], t[i], &c, e->cor)) { e->fundo = (c >> 24) >= 0x40 ? c : 0; break; }
        /* gradiente: guarda o texto da função; a pintura monta as paradas no tamanho da caixa */
        e->grad = NULL;
        for (const char *g = v; *g; g++) {
            if (!(igual_n(g, "linear-gradient(", 16) || igual_n(g, "radial-gradient(", 16) || igual_n(g, "repeating-linear-gradient(", 26) || igual_n(g, "repeating-radial-gradient(", 26))) continue;
            const char *f = g; int prof = 0;
            for (; *f; f++) { if (*f == '(') prof++; else if (*f == ')' && --prof == 0) { f++; break; } }
            e->grad = m_dup(m, g, (int)(f - g));
            /* a cor de fundo é só a que vem fora da função */
            e->fundo = 0;
            const char *antes[6]; int ta[6];
            int ka = palavras(v, (int)(g - v), antes, ta, 6);
            for (int z = 0; z < ka; z++) if (ler_cor(antes[z], ta[z], &c, e->cor)) e->fundo = (c >> 24) >= 0x40 ? c : 0;
            const char *dep = f; int kd = palavras(dep, nv - (int)(dep - v), antes, ta, 6);
            for (int z = 0; z < kd; z++) if (ler_cor(antes[z], ta[z], &c, e->cor)) e->fundo = (c >> 24) >= 0x40 ? c : 0;
            break;
        }
        break;
    }
    case PR_FSIZE: tamanho_fonte(e, v, pai); break;
    case PR_FWEIGHT: { int w = ler_peso_de(v, pai ? pai->pesonum : 400); if (w >= 0) { e->pesonum = (uint16_t)w; e->peso = w >= 600; } break; }
    case PR_FSTRETCH: { int l = ler_largura(v); if (l > 0) e->largura = (uint16_t)l; break; }
    case PR_FVS: e->fvs = igual(v, "normal") ? NULL : m_dup(m, v, nv); break;
    case PR_FILL: e->svg_fill = m_dup(m, v, nv); break;
    case PR_STROKE: e->svg_stroke = m_dup(m, v, nv); break;
    case PR_SWIDTH: e->svg_sw = m_dup(m, v, nv); break;
    case PR_LSPACING:
        if (igual(v, "normal")) e->ls64 = 0;
        else if (ler_medida_m(v, nv, &md) && md.u != U_PCT && md.u != U_AUTO) {
            /* em/rem em 1/64 px: v vem em centésimos */
            int x = md.u == U_EM ? md.v * e->tam * 64 / 100 : md.u == U_REM ? md.v * rem_px * 64 / 100 : md.u == U_PX ? md.v * 64 : 0;
            e->ls64 = (int16_t)(x < -32000 ? -32000 : x > 32000 ? 32000 : x);
        }
        break;
    case PR_FSTYLE: e->italico = igual(v, "italic") || igual(v, "oblique"); break;
    case PR_FFAMILY: { int f = achar_familia(m, v); e->fam = (int8_t)(f == -2 ? -1 : f); e->generica = (uint8_t)generica_de(v); break; }
    case PR_FONT: {
        { int f = achar_familia(m, v); e->fam = (int8_t)(f == -2 ? -1 : f); }
        { const char *q = v; int tem = 0; for (; *q; q++) if (*q == ',' || ((q == v || eh_esp(q[-1])) && (*q == '"' || *q == '\'' || (*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z')))) tem = 1;
          if (tem) { /* a família é o que vem depois do tamanho */
              const char *t = v; while (*t) { if (eh_dig(*t)) { while (*t && !eh_esp(*t)) t++; break; } t++; }
              while (*t && eh_esp(*t)) t++;
              if (*t) e->generica = (uint8_t)generica_de(t);
          } }
        e->pesonum = 400; e->peso = 0; e->largura = 1000; e->italico = 0;
        int k = palavras(v, nv, p, t, 6);
        for (int i = 0; i < k; i++) {
            char w[24]; int tw = t[i] < 23 ? t[i] : 23;
            memcpy(w, p[i], (size_t)tw); w[tw] = 0;
            char *barra = acha_char(w, '/');
            if (barra) *barra = 0;
            int pw = ler_peso_de(w, pai ? pai->pesonum : 400);
            if (pw >= 0 && !eh_dig(w[0]) && !igual(w, "normal")) { e->pesonum = (uint16_t)pw; e->peso = pw >= 600; }
            else if (eh_dig(w[0]) && pw >= 0 && !barra && !acha_char(w, '%') && tw == 3 && w[1] == '0' && w[2] == '0') { e->pesonum = (uint16_t)pw; e->peso = pw >= 600; }
            else if (ler_largura(w) > 0 && !eh_dig(w[0]) && !igual(w, "normal")) e->largura = (uint16_t)ler_largura(w);
            else if (igual(w, "italic")) e->italico = 1;
            else if (ler_medida_m(w, (int)tam_texto(w), &md) && md.u != U_PX) tamanho_fonte(e, w, pai);
            else if (ler_medida_m(w, (int)tam_texto(w), &md) && md.u == U_PX && md.v > 0) tamanho_fonte(e, w, pai);
        }
        {   /* D271: "tamanho/entrelinha"; sem a barra, a entrelinha volta a normal */
            const char *b = acha_char(v, '/');
            if (b) {
                b++;
                while (*b && eh_esp(*b)) b++;
                int nb = 0;
                while (b[nb] && !eh_esp(b[nb])) nb++;
                char lh[24];
                if (nb > 0 && nb < 23) { memcpy(lh, b, (size_t)nb); lh[nb] = 0; aplicar(m, n, PR_LHEIGHT, lh, pai); }
            } else if (k > 1) e->linha.u = U_AUTO;
        }
        break;
    }
    case PR_TALIGN:
        e->alinha = igual(v, "center") || igual(v, "-webkit-center") ? 1 : (igual(v, "right") || igual(v, "end") || igual(v, "-webkit-right")) ? 2 : igual(v, "justify") ? 0 : 0;
        break;
    case PR_TDECO: case PR_TDLINE:
        e->sublinha = strstr_m(v, "underline"); e->risca = strstr_m(v, "line-through");
        if (prop == PR_TDECO) {      /* a cor da decoração, se vier no atalho (D271) */
            int k = palavras(v, nv, p, t, 5);
            e->tem_cor_deco = 0;
            for (int i = 0; i < k; i++) if (!igual_n(p[i], "underline", 9) && !igual_n(p[i], "none", 4) && ler_cor(p[i], t[i], &c, e->cor)) { e->cor_deco = c; e->tem_cor_deco = 1; }
        }
        break;
    case PR_TDCOLOR: if (ler_cor(v, nv, &c, e->cor)) { e->cor_deco = c; e->tem_cor_deco = 1; } break;
    case PR_TINDENT: if (ler_medida_m(v, nv, &md)) { if (md.u == U_EM || md.u == U_REM) { md.v = px_de(&md, e->tam); md.u = U_PX; } e->recuo = md; } break;
    case PR_WSPACING: if (igual(v, "normal")) e->esp_pal = 0; else if (ler_medida_m(v, nv, &md) && (md.u == U_PX || md.u == U_EM || md.u == U_REM)) { int x = px_de(&md, e->tam); e->esp_pal = (int16_t)(x > 2000 ? 2000 : x < -2000 ? -2000 : x); } break;
    case PR_OWRAP: case PR_WWRAP: e->parte = (uint8_t)((e->parte & 2) | (strstr_m(v, "anywhere") || strstr_m(v, "break-word") ? 1 : 0)); break;
    case PR_WBREAK: e->parte = (uint8_t)(strstr_m(v, "break-all") ? (e->parte | 2) : strstr_m(v, "break-word") ? ((e->parte & ~2) | 1) : (e->parte & ~2)); break;
    case PR_LHEIGHT:
        if (igual(v, "normal")) e->linha.u = U_AUTO;
        else if (ler_medida_m(v, nv, &md)) {
            int u; int x = num100(v, nv, &u);
            if (u == nv) { e->linha.u = U_NONE; e->linha.v = x; }               /* número: fator x100 */
            else if (md.u == U_PCT) { e->linha.u = U_NONE; e->linha.v = md.v / 100; }
            else { e->linha.u = U_PX; e->linha.v = px_de(&md, e->tam); }
        }
        break;
    case PR_WSPACE: e->branco = igual(v, "pre") || igual(v, "pre-wrap") || igual(v, "break-spaces") ? 1 : igual(v, "nowrap") ? 2 : igual(v, "pre-line") ? 0 : 0; break;
    case PR_LIST: case PR_LISTTYPE:
        if (strstr_m(v, "none")) e->lista = 0;
        else if (strstr_m(v, "decimal")) e->lista = 2;
        else if (strstr_m(v, "disc") || strstr_m(v, "circle") || strstr_m(v, "square")) e->lista = 1;
        else if (prop == PR_LISTTYPE) e->lista = 1;
        break;
    case PR_BSPACING: { medida_t m; if (ler_medida_m(v, (int)tam_texto(v), &m)) { int x = px_de(&m, e->tam); e->esp_cel = (uint8_t)((x < 0 ? 0 : x > 200 ? 200 : x) + 1); } break; }
    case PR_BCOLLAPSE: e->colapsa = igual(v, "collapse"); break;
    case PR_TLAYOUT: e->tfixa = igual(v, "fixed"); break;
    case PR_VISIBILITY: e->visivel = igual(v, "hidden") || igual(v, "collapse") ? 1 : 0; break;
    case PR_OVERFLOW: case PR_OVX: case PR_OVY: {
        const char *w[2]; int tw[2];
        int kw = palavras(v, nv, w, tw, 2);
        uint8_t vx = 255, vy = 255;
        for (int q = 0; q < kw; q++) {
            uint8_t o = tw[q] == 7 && igual_n(w[q], "visible", 7) ? 0 : (tw[q] == 6 && igual_n(w[q], "hidden", 6)) || (tw[q] == 4 && igual_n(w[q], "clip", 4)) ? 1 :
                        (tw[q] == 4 && igual_n(w[q], "auto", 4)) || (tw[q] == 7 && igual_n(w[q], "overlay", 7)) ? 2 : tw[q] == 6 && igual_n(w[q], "scroll", 6) ? 3 : 255;
            if (q == 0) vx = vy = o; else vy = o;
        }
        if (prop == PR_OVX) { if (vx != 255) e->ovx = vx; }
        else if (prop == PR_OVY) { if (vx != 255) e->ovy = vx; }
        else { if (vx != 255) e->ovx = vx; if (vy != 255) e->ovy = vy; }
        e->corta = (e->ovx || e->ovy) ? 1 : 0;
        break;
    }
    case PR_BOXSIZING: e->caixa_borda = igual(v, "border-box"); break;
    case PR_FDIR: e->dir = strstr_m(v, "column") ? 1 : 0; if (strstr_m(v, "reverse")) e->dir |= 2; break;
    case PR_FWRAP: e->quebra = strstr_m(v, "wrap") && !igual(v, "nowrap"); break;
    case PR_FFLOW:
        e->dir = strstr_m(v, "column") ? 1 : 0;
        e->quebra = strstr_m(v, "wrap") && !strstr_m(v, "nowrap");
        break;
    case PR_JUSTIFY: case PR_PCONTENT:
        e->justifica = strstr_m(v, "space-between") ? 4 : strstr_m(v, "space-around") ? 5 : strstr_m(v, "space-evenly") ? 6 : strstr_m(v, "center") ? 1 :
                       (strstr_m(v, "end") || strstr_m(v, "right")) ? 2 : 0;
        if (prop == PR_PCONTENT) e->alinha_conteudo = e->justifica;
        break;
    case PR_ACONTENT: e->alinha_conteudo = strstr_m(v, "space-between") ? 4 : strstr_m(v, "space-around") ? 5 : strstr_m(v, "space-evenly") ? 6 : strstr_m(v, "center") ? 1 :
                                           strstr_m(v, "end") ? 2 : strstr_m(v, "start") ? 3 : 0; break;
    case PR_AITEMS: case PR_PITEMS: {
        int k = palavras(v, nv, p, t, 2);
        if (k) e->alinha_itens = igual_n(p[0], "center", 6) && t[0] == 6 ? 1 : strstr_m(p[0], "end") == p[0] || (t[0] > 5 && igual_n(p[0], "flex-end", 8)) ? 2 :
                                 (strstr_m(v, "start") == p[0] || igual_n(p[0], "flex-start", 10) || igual_n(p[0], "baseline", 8)) ? 3 : 0;
        if (prop == PR_PITEMS && k) { const char *j = p[k - 1]; e->just_itens = igual_n(j, "center", 6) ? 2 : igual_n(j, "end", 3) || igual_n(j, "flex-end", 8) ? 3 : igual_n(j, "start", 5) || igual_n(j, "flex-start", 10) ? 1 : 0; }
        break;
    }
    case PR_JITEMS: e->just_itens = strstr_m(v, "center") ? 2 : strstr_m(v, "end") || strstr_m(v, "right") ? 3 : strstr_m(v, "start") || strstr_m(v, "left") ? 1 : 0; break;
    case PR_JSELF: e->just_si = strstr_m(v, "center") ? 2 : strstr_m(v, "end") || strstr_m(v, "right") ? 3 : strstr_m(v, "start") || strstr_m(v, "left") ? 1 : strstr_m(v, "stretch") ? 4 : 0; break;
    case PR_PSELF: {
        int k = palavras(v, nv, p, t, 2);
        if (k) { e->alinha_si = strstr_m(p[0], "center") == p[0] ? 2 : strstr_m(p[0], "end") == p[0] ? 3 : strstr_m(p[0], "start") == p[0] ? 4 : strstr_m(p[0], "stretch") == p[0] ? 1 : 0;
                 const char *j = p[k - 1]; e->just_si = igual_n(j, "center", 6) ? 2 : igual_n(j, "end", 3) ? 3 : igual_n(j, "start", 5) ? 1 : igual_n(j, "stretch", 7) ? 4 : 0; }
        break;
    }
    case PR_GTR: {          /* grid-template-rows: as mesmas regras das colunas, até 8 linhas */
        estilo_t *tmp = m_novo(m, sizeof(estilo_t));
        if (!tmp) break;
        trilhas(tmp, v);
        e->n_lin = tmp->col_rep_auto ? 0 : (uint8_t)(tmp->n_col > 8 ? 8 : tmp->n_col);
        for (int i = 0; i < e->n_lin; i++) { e->lin[i] = tmp->col[i]; if (e->lin[i].u == U_EM || e->lin[i].u == U_REM) { e->lin[i].v = px_de(&e->lin[i], e->tam); e->lin[i].u = U_PX; } }
        break;
    }
    case PR_GAR: if (ler_medida_m(v, nv, &md)) { if (md.u == U_EM || md.u == U_REM) { md.v = px_de(&md, e->tam); md.u = U_PX; } e->lin_auto = md; } break;
    case PR_GAF: e->fluxo_col = strstr_m(v, "column") != NULL; break;
    case PR_GRE: { int u; int x = num100(v, nv, &u) / 100; if (u && e->g_lin > 0 && x > e->g_lin) e->g_lspan = (int8_t)(x - e->g_lin); else if (nv > 5 && igual_n(v, "span", 4)) { x = num100(v + 5, nv - 5, &u) / 100; if (u && x > 0) e->g_lspan = (int8_t)x; } break; }
    case PR_ASELF: e->alinha_si = strstr_m(v, "center") ? 2 : strstr_m(v, "end") ? 3 : strstr_m(v, "start") ? 4 : strstr_m(v, "stretch") ? 1 : 0; break;
    case PR_GROW: { int u; int x = num100(v, nv, &u); if (u) e->cresce = (int16_t)(x > 30000 ? 30000 : x); break; }
    case PR_SHRINK: { int u; int x = num100(v, nv, &u); if (u) e->encolhe = (int16_t)(x > 30000 ? 30000 : x); break; }
    case PR_BASIS: if (ler_medida_m(v, nv, &md)) e->base = md; if (igual(v, "content")) e->base.u = U_AUTO; break;
    case PR_FLEX: {
        if (igual(v, "none")) { e->cresce = 0; e->encolhe = 0; e->base.u = U_AUTO; break; }
        if (igual(v, "auto")) { e->cresce = 100; e->encolhe = 100; e->base.u = U_AUTO; break; }
        int k = palavras(v, nv, p, t, 3), u;
        int x = k ? num100(p[0], t[0], &u) : 0;
        if (k && u == t[0]) {
            e->cresce = (int16_t)x; e->encolhe = 100; e->base.u = U_PX; e->base.v = 0;
            if (k > 1) { int y = num100(p[1], t[1], &u); if (u == t[1]) e->encolhe = (int16_t)y; else if (ler_medida_m(p[1], t[1], &md)) e->base = md; }
            if (k > 2 && ler_medida_m(p[2], t[2], &md)) e->base = md;
        } else if (k && ler_medida_m(p[0], t[0], &md)) { e->base = md; e->cresce = 100; }
        break;
    }
    case PR_GAP: {
        int k = palavras(v, nv, p, t, 2);
        if (k && ler_medida_m(p[0], t[0], &md)) { if (md.u == U_EM || md.u == U_REM) { md.v = px_de(&md, e->tam); md.u = U_PX; } e->vao_l = md; e->vao_c = md; }
        if (k > 1 && ler_medida_m(p[1], t[1], &md)) { if (md.u == U_EM || md.u == U_REM) { md.v = px_de(&md, e->tam); md.u = U_PX; } e->vao_c = md; }
        break;
    }
    case PR_RGAP: if (ler_medida_m(v, nv, &md)) { if (md.u == U_EM || md.u == U_REM) { md.v = px_de(&md, e->tam); md.u = U_PX; } e->vao_l = md; } break;
    case PR_CGAP: if (ler_medida_m(v, nv, &md)) { if (md.u == U_EM || md.u == U_REM) { md.v = px_de(&md, e->tam); md.u = U_PX; } e->vao_c = md; } break;
    case PR_ORDER: { int u; int x = num100(v, nv, &u); if (u) e->ordem = (int16_t)(x / 100); break; }
    case PR_GTC: trilhas(e, v); break;
    case PR_GCOL: coluna_grid(e, v); break;
    case PR_GCS: { int u; int x = num100(v, nv, &u); if (u) e->g_ini = (int8_t)(x / 100); else if (nv > 5 && igual_n(v, "span", 4)) coluna_grid(e, v); break; }
    case PR_GCE: { int u; int x = num100(v, nv, &u) / 100; if (u && x == -1) e->g_span = -1; else if (u && e->g_ini && x > e->g_ini) e->g_span = (int8_t)(x - e->g_ini); else if (nv > 5 && igual_n(v, "span", 4)) coluna_grid(e, v); break; }
    case PR_GROW_L: {
        estilo_t tmp = *e;
        coluna_grid(&tmp, v);
        e->g_lin = tmp.g_ini; e->g_lspan = tmp.g_span < 1 ? 1 : tmp.g_span;
        break;
    }
    case PR_GTA: e->areas = igual(v, "none") ? NULL : v; break;
    case PR_GAREA: {
        int k = palavras(v, nv, p, t, 6);
        if (k == 1 && !eh_dig(p[0][0]) && p[0][0] != '-') { e->area = m_dup(m, p[0], t[0]); break; }
        /* "linha-ini / col-ini / linha-fim / col-fim" */
        int nums[4] = { 0, 0, 0, 0 }, q = 0, u;
        for (int i = 0; i < k && q < 4; i++) { if (p[i][0] == '/') continue; nums[q++] = num100(p[i], t[i], &u) / 100; }
        if (nums[0] > 0) { e->g_lin = (int8_t)nums[0]; e->g_lspan = (int8_t)(nums[2] > nums[0] ? nums[2] - nums[0] : 1); }
        if (nums[1] > 0) { e->g_ini = (int8_t)nums[1]; e->g_span = (int8_t)(nums[3] > nums[1] ? nums[3] - nums[1] : nums[3] == -1 ? -1 : 1); }
        break;
    }
    case PR_MINLINE: case PR_MBLOCK: case PR_PINLINE: case PR_PBLOCK: {
        medida_t q[4]; int k = palavras(v, nv, p, t, 2);
        if (!k || !ler_medida_m(p[0], t[0], &q[0])) break;
        q[1] = q[0];
        if (k > 1) ler_medida_m(p[1], t[1], &q[1]);
        for (int i = 0; i < 2; i++) if (q[i].u == U_EM || q[i].u == U_REM) { q[i].v = px_de(&q[i], e->tam); q[i].u = U_PX; }
        medida_t *alvo = prop == PR_MINLINE || prop == PR_MBLOCK ? e->marg : e->pad;
        if (prop == PR_MINLINE || prop == PR_PINLINE) { alvo[3] = q[0]; alvo[1] = q[1]; } else { alvo[0] = q[0]; alvo[2] = q[1]; }
        break;
    }
    case PR_CONTENT: e->conteudo = v; break;
    case PR_MASK: { int un; const char *u = ler_url(v, &un); e->mascara = !strstr_m(v, "none") || u; e->mask_url = u ? m_dup(m, u, un) : NULL; break; }
    case PR_OPACITY: { int u; int x = num100(v, nv, &u); if (u) { if (u < nv && v[u] == '%') x /= 100; if (x < 0) x = 0; if (x > 100) x = 100; e->opac = (uint8_t)(x * 255 / 100); e->opaco0 = x <= 0; } break; }
    case PR_ARATIO: {       /* "16 / 9", "1.5", "auto 4/3" */
        int k = palavras(v, nv, p, t, 4), nn = 0, u; int16_t r[2] = { 0, 100 };
        for (int i = 0; i < k && nn < 2; i++) {
            const char *q = p[i]; int tq = t[i];
            while (tq > 0) {
                if (*q == '/') { q++; tq--; continue; }
                int x = num100(q, tq, &u);
                if (!u) break;
                if (nn < 2) r[nn++] = (int16_t)(x > 30000 ? 30000 : x);
                q += u; tq -= u;
            }
        }
        if (nn && r[0] > 0 && r[1] > 0) { e->razao_l = r[0]; e->razao_a = r[1]; } else { e->razao_l = e->razao_a = 0; }
        break;
    }
    case PR_OFIT: e->encaixe = igual(v, "contain") ? 1 : igual(v, "cover") ? 2 : igual(v, "none") ? 3 : igual(v, "scale-down") ? 4 : 0; break;
    case PR_OPOS: e->encaixe_pos = v; break;
    case PR_BSHADOW: e->sombra = (nv == 4 && igual_n(v, "none", 4)) ? NULL : v; break;
    case PR_TSHADOW: e->sombra_txt = (nv == 4 && igual_n(v, "none", 4)) ? NULL : v; break;
    case PR_OUTLINE: {       /* largura, estilo e cor em qualquer ordem */
        int k = palavras(v, nv, p, t, 4);
        e->contorno = 3; e->contorno_sem = 1; e->cor_contorno = 0;
        for (int i = 0; i < k; i++) {
            int w = largura_borda(p[i], t[i], e->tam);
            if (w >= 0) { e->contorno = (int16_t)w; if (w == 0) e->contorno_sem = 1; }
            else if ((t[i] == 4 && igual_n(p[i], "none", 4)) || (t[i] == 6 && igual_n(p[i], "hidden", 6))) e->contorno_sem = 1;
            else if (t[i] >= 4 && (igual_n(p[i], "solid", 5) || igual_n(p[i], "dotted", 6) || igual_n(p[i], "dashed", 6) || igual_n(p[i], "double", 6) ||
                                   igual_n(p[i], "auto", 4) || igual_n(p[i], "groove", 6) || igual_n(p[i], "ridge", 5) || igual_n(p[i], "inset", 5) || igual_n(p[i], "outset", 6))) e->contorno_sem = 0;
            else if (ler_cor(p[i], t[i], &c, e->cor)) e->cor_contorno = c;
        }
        break;
    }
    case PR_OUTW: { int w = largura_borda(v, nv, e->tam); if (w >= 0) e->contorno = (int16_t)w; break; }
    case PR_OUTC: if (ler_cor(v, nv, &c, e->cor)) e->cor_contorno = c; break;
    case PR_OUTS: e->contorno_sem = (igual(v, "none") || igual(v, "hidden")); if (!e->contorno_sem && !e->contorno) e->contorno = 3; break;
    case PR_OUTO: if (ler_medida_m(v, nv, &md)) e->contorno_des = (int16_t)px_de(&md, e->tam); break;
    case PR_TTRANSFORM: e->maiusc = igual(v, "uppercase") ? 1 : igual(v, "lowercase") ? 2 : igual(v, "capitalize") ? 3 : 0; break;
    case PR_VALIGN: e->vert = igual(v, "middle") ? 1 : igual(v, "top") ? 2 : igual(v, "bottom") ? 3 : 0; break;
    case PR_ZINDEX: { int u; int x = num100(v, nv, &u); if (u) { e->z = (int16_t)(x / 100); e->z_def = 1; } else e->z_def = 0; break; }
    case PR_TRANSFORM: e->tf_txt = igual(v, "none") ? NULL : m_dup(m, v, nv); break;
    case PR_FILTER:
        e->filtro = (nv == 4 && igual_n(v, "none", 4)) ? NULL : m_dup(m, v, nv);
        filtro_analisar(e->filtro, &e->fil);
        break;
    case PR_ANIM: {
        /* o atalho repõe tudo no inicial e depois distribui os valores */
        e->an_nome = e->an_dur = e->an_iter = e->an_delay = e->an_preenche = NULL;
        const char *pp[8]; int tt[8];
        int k = palavras(v, nv, pp, tt, 8), ntempo = 0;
        for (int i = 0; i < k; i++) {
            if (!tt[i]) continue;
            if (igual_n(pp[i], "infinite", 8)) { e->an_iter = m_dup(m, pp[i], tt[i]); continue; }
            if (igual_n(pp[i], "forwards", 8) || igual_n(pp[i], "backwards", 9) || igual_n(pp[i], "both", 4)) {
                e->an_preenche = m_dup(m, pp[i], tt[i]);
                continue;
            }
            if (igual_n(pp[i], "none", 4)) { if (e->an_nome) e->an_preenche = m_dup(m, pp[i], tt[i]); continue; }
            int u; num100(pp[i], tt[i], &u);
            bool tempo = u && u < tt[i] && (pp[i][u] == 's' || pp[i][u] == 'm');
            if (tempo) {
                if (ntempo == 0) e->an_dur = m_dup(m, pp[i], tt[i]);
                else if (ntempo == 1) e->an_delay = m_dup(m, pp[i], tt[i]);
                ntempo++;
                continue;
            }
            if (u == tt[i] && eh_dig(pp[i][0])) { e->an_iter = m_dup(m, pp[i], tt[i]); continue; }
            if (!e->an_nome) e->an_nome = m_dup(m, pp[i], tt[i]);
        }
        break;
    }
    case PR_ANIMNAME: e->an_nome = (nv == 4 && igual_n(v, "none", 4)) ? NULL : m_dup(m, v, nv); break;
    case PR_ANIMDUR: e->an_dur = m_dup(m, v, nv); break;
    case PR_ANIMITER: e->an_iter = m_dup(m, v, nv); break;
    case PR_ANIMDELAY: e->an_delay = m_dup(m, v, nv); break;
    case PR_ANIMFILL: e->an_preenche = m_dup(m, v, nv); break;
    case PR_TRANS: trans_atalho(m, n, v, nv); break;
    case PR_TRANSPROP: trans_lista_prop(n, v, nv); break;
    case PR_TRANSDUR: trans_lista_tempo(n, v, nv, false); break;
    case PR_TRANSDELAY: trans_lista_tempo(n, v, nv, true); break;
    case PR_TRANSEASE: trans_lista_curva(n, v, nv); break;
    default: break;
    }
}

/* ---------------------------------------------------------------- cascata */

/* ============================================================ filtro CSS
 * A propriedade filter (grayscale, brightness, opacity, blur) é aplicada na
 * pintura: as cores do fundo, da borda e do texto de um elemento passam por
 * ela. O texto herda o filtro do contentor (o do antepassado mais próximo
 * que declara filter), como o enunciado do motor pede.
 *
 * O desfoque é uma aproximação por caixa: uma passagem horizontal e outra
 * vertical sobre a região do elemento. */

static bool filtro_num(const char *v, int n, int *x100, bool *pct)
{
    int u; int x = num100(v, n, &u);
    if (!u) return false;
    *pct = false;
    if (u < n && v[u] == '%') { *pct = true; u++; }
    *x100 = x;
    return true;
}

/* Analisa "grayscale(1) brightness(1.2) opacity(.5) blur(4px)". */
static void filtro_analisar(const char *v, filtro_t *f)
{
    memset(f, 0, sizeof *f);
    if (!v || !v[0]) return;
    if (igual(v, "none")) return;
    const char *p = v;
    while (*p) {
        while (*p == ' ' || *p == ',' || *p == '\t' || *p == '\n' || *p == '\r') p++;
        if (!*p) break;
        const char *ini = p;
        while (*p && *p != '(') p++;
        if (!*p) break;
        int nn = (int)(p - ini);
        while (nn && eh_esp(ini[nn - 1])) nn--;
        p++;
        const char *a = p;
        while (*p && *p != ')') p++;
        const char *b = p;
        if (*p) p++;
        int x100; bool pct;
        if (nn == 9 && igual_n(ini, "grayscale", 9) && filtro_num(a, (int)(b - a), &x100, &pct)) {
            int val = pct ? x100 / 100 : x100;      /* 0..100 */
            if (val < 0) val = 0;
            if (val > 100) val = 100;
            f->ativo = 1; f->tem_cinza = 1;
            f->cinza = (uint8_t)(val * 255 / 100);
        } else if (nn == 10 && igual_n(ini, "brightness", 10) && filtro_num(a, (int)(b - a), &x100, &pct) && !pct) {
            int val = x100;                        /* x100 (100 = normal) */
            if (val < 0) val = 0;
            if (val > 2500) val = 2500;
            f->ativo = 1; f->tem_brilho = 1;
            f->brilho = (int16_t)val;
        } else if (nn == 7 && igual_n(ini, "opacity", 7) && filtro_num(a, (int)(b - a), &x100, &pct)) {
            int val = pct ? x100 / 100 : x100;      /* 0..100 */
            if (val < 0) val = 0;
            if (val > 100) val = 100;
            f->ativo = 1; f->tem_opac = 1;
            f->opac = (uint8_t)(val * 255 / 100);
        } else if (nn == 4 && igual_n(ini, "blur", 4)) {
            medida_t md;
            int r = 0;
            if (ler_medida_m(a, (int)(b - a), &md)) {
                r = md.u == U_PX ? md.v : md.u == U_EM ? md.v * 16 / 100 : 0;
            } else {
                int u; int x = num100(a, (int)(b - a), &u);
                if (u) r = x / 100;
            }
            if (r > 0) { f->ativo = 1; if (r > 64) r = 64; f->desf = (int16_t)r; }
        }
    }
}

/* Um filtro sobrepõe-se ao herdado função a função. */
static void filtro_mistura(filtro_t *f, const filtro_t *p)
{
    if (!p || !p->ativo) return;
    f->ativo = 1;
    if (p->tem_cinza) { f->cinza = p->cinza; f->tem_cinza = 1; }
    if (p->tem_brilho) { f->brilho = p->brilho; f->tem_brilho = 1; }
    if (p->tem_opac) { f->opac = p->opac; f->tem_opac = 1; }
}

/* O filtro de um nó: o da cadeia de antepassados (do mais externo para o
 * mais interno) com o próprio por cima. */
static void filtro_cadeia(no_m *n, filtro_t *f)
{
    memset(f, 0, sizeof *f);
    no_m *pilha[24]; int np = 0;
    for (no_m *q = n; q && np < 24; q = q->pai) pilha[np++] = q;
    for (int i = np - 1; i >= 0; i--) filtro_mistura(f, &pilha[i]->e.fil);
}

/* Aplica o filtro a uma cor (0xAARRGGBB). */
static uint32_t filtro_cor(uint32_t cor, const filtro_t *f)
{
    if (!f || !f->ativo) return cor;
    uint32_t a = cor >> 24;
    uint32_t r = (cor >> 16) & 255, g = (cor >> 8) & 255, b = cor & 255;
    if (f->tem_cinza && f->cinza) { uint32_t l = (r * 77 + g * 151 + b * 28) >> 8; r = g = b = l; }
    if (f->tem_brilho && f->brilho != 100) {
        int v = f->brilho;
        uint32_t nr = (uint32_t)((int64_t)r * v / 100), ng = (uint32_t)((int64_t)g * v / 100), nb = (uint32_t)((int64_t)b * v / 100);
        r = nr > 255 ? 255 : nr; g = ng > 255 ? 255 : ng; b = nb > 255 ? 255 : nb;
    }
    if (f->tem_opac && f->opac != 255) a = a * f->opac / 255;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

/* ========================================================== animações CSS
 * @keyframes nome { 0% { ... } 100% { ... } } com a propriedade animation.
 * O motor não tem relógio: quem chama motor_tick dá o instante. */

/* "1s" -> 1000 ms, "250ms" -> 250 ms. */
static int tempo_css_ms(const char *v)
{
    if (!v) return 0;
    int n = (int)tam_texto(v);
    int u; int x = num100(v, n, &u);
    if (!u) return 0;
    if (u < n && (v[u] == 'm' || v[u] == 'M')) return x / 100;
    if (u < n && (v[u] == 's' || v[u] == 'S')) return x * 10;
    return x / 100;
}

static anim_m *anim_acha(motor_t *m, const char *nome)
{
    if (!nome || !nome[0]) return NULL;
    for (int i = 0; i < m->n_anims; i++) if (igual(m->anims[i].nome, nome)) return &m->anims[i];
    return NULL;
}

/* A animação mexe na opacidade? (então o grupo de opacidade é preciso) */
static bool anim_tem_opac(anim_m *a)
{
    if (!a) return false;
    for (int i = 0; i < a->nq; i++)
        for (int k = 0; k < a->q[i].nd; k++)
            if (a->q[i].d[k].prop == PR_OPACITY) return true;
    return false;
}

static const char *anim_decl(const decl_t *d, int nd, int prop)
{
    for (int i = 0; i < nd; i++) if (d[i].prop == prop) return d[i].valor;
    return NULL;
}

/* Valor de uma propriedade animável: cor (0xRRGGBB) ou número (x100). */
typedef struct { uint32_t cor; int num; } avalor_t;

static bool anim_valor(const char *v, int prop, avalor_t *r)
{
    if (!v) return false;
    memset(r, 0, sizeof *r);
    int n = (int)tam_texto(v);
    if (prop == PR_OPACITY) {
        int u; int x = num100(v, n, &u);
        if (!u) return false;
        if (u < n && v[u] == '%') x /= 100;
        if (x < 0) x = 0;
        if (x > 100) x = 100;
        r->num = x;
        return true;
    }
    uint32_t c;
    if (!ler_cor(v, n, &c, 0x000000)) return false;
    r->cor = c & 0xFFFFFF;
    return true;
}

static uint32_t anim_mistura_cor(uint32_t a, uint32_t b, int f)
{
    uint32_t r = (uint32_t)((((a >> 16) & 255) * (10000 - f) + ((b >> 16) & 255) * f) / 10000);
    uint32_t g = (uint32_t)((((a >> 8) & 255) * (10000 - f) + ((b >> 8) & 255) * f) / 10000);
    uint32_t bl = (uint32_t)(((a & 255) * (10000 - f) + (b & 255) * f) / 10000);
    return (r << 16) | (g << 8) | bl;
}

/* Interpola os quadros em torno de prog (0..10000) e escreve no estilo. */
static void anim_interpola(anim_m *a, int prog, no_m *n, estilo_t *e)
{
    if (!a || a->nq <= 0) return;
    int i0 = -1, i1 = -1;
    for (int i = 0; i < a->nq; i++) {
        if (a->q[i].pct <= prog) { i0 = i; if (a->q[i].pct == prog) { i1 = i; break; } }
        else { i1 = i; break; }
    }
    if (i0 < 0) { i0 = 0; i1 = a->nq > 1 ? 1 : 0; }
    if (i1 < 0) i1 = i0;
    int f = 0;
    if (a->q[i1].pct > a->q[i0].pct) f = (prog - a->q[i0].pct) * 10000 / (a->q[i1].pct - a->q[i0].pct);
    if (f < 0) f = 0;
    if (f > 10000) f = 10000;
    static const int props[] = { PR_COLOR, PR_BGCOLOR, PR_BCOLOR, PR_BTC, PR_BR, PR_BB, PR_BL, PR_OPACITY, 0 };
    for (int pi = 0; props[pi]; pi++) {
        int prop = props[pi];
        const char *v0 = anim_decl(a->q[i0].d, a->q[i0].nd, prop);
        const char *v1 = anim_decl(a->q[i1].d, a->q[i1].nd, prop);
        if (!v0 && !v1) continue;
        uint32_t cor_base = 0;
        int num_base = 0, lado = 0;
        switch (prop) {
        case PR_COLOR: cor_base = n->anim_cor & 0xFFFFFF; break;
        case PR_BGCOLOR: cor_base = n->anim_fundo & 0xFFFFFF; break;
        case PR_BCOLOR: case PR_BTC: case PR_BR: case PR_BB: case PR_BL:
            lado = prop == PR_BCOLOR ? 0 : prop == PR_BTC ? 0 : prop == PR_BR ? 1 : prop == PR_BB ? 2 : 3;
            cor_base = n->anim_borda[lado] ? (n->anim_borda[lado] & 0xFFFFFF) : (n->anim_cor & 0xFFFFFF);
            break;
        case PR_OPACITY: num_base = n->anim_opac * 100 / 255; break;
        }
        uint32_t cor0 = cor_base, cor1 = cor_base;
        int num0 = num_base, num1 = num_base;
        avalor_t A;
        if (v0 && anim_valor(v0, prop, &A)) { if (prop == PR_OPACITY) num0 = A.num; else cor0 = A.cor; }
        if (v1 && anim_valor(v1, prop, &A)) { if (prop == PR_OPACITY) num1 = A.num; else cor1 = A.cor; }
        if (prop == PR_OPACITY) {
            int x = num0 + (num1 - num0) * f / 10000;
            if (x < 0) x = 0;
            if (x > 100) x = 100;
            e->opac = (uint8_t)(x * 255 / 100);
            e->opaco0 = (uint8_t)(x <= 0);
        } else {
            uint32_t c = anim_mistura_cor(cor0, cor1, f);
            switch (prop) {
            case PR_COLOR: e->cor = c; break;
            case PR_BGCOLOR: e->fundo = 0xFF000000u | c; break;
            case PR_BCOLOR: for (int i = 0; i < 4; i++) e->cor_borda[i] = 0xFF000000u | c; break;
            case PR_BTC: e->cor_borda[0] = 0xFF000000u | c; break;
            case PR_BR: e->cor_borda[1] = 0xFF000000u | c; break;
            case PR_BB: e->cor_borda[2] = 0xFF000000u | c; break;
            case PR_BL: e->cor_borda[3] = 0xFF000000u | c; break;
            }
        }
    }
}

/* Aplica as animações ao instante ms. Devolve true se algum valor mudou
 * (a página precisa de ser repintada). */
static bool anim_aplicar(motor_t *m, unsigned ms)
{
    bool mudou = false;
    for (no_m *n = m->raiz; n; n = proximo_no(n)) {
        if (n->texto) continue;
        estilo_t *e = &n->e;
        if (!e->an_nome) continue;
        anim_m *a = anim_acha(m, e->an_nome);
        if (!a || a->nq <= 0) continue;
        /* a base: o estilo da cascata (sem animação) */
        if (n->anim_gen != m->ger_estilo) {
            n->anim_cor = e->cor; n->anim_fundo = e->fundo;
            for (int i = 0; i < 4; i++) n->anim_borda[i] = e->cor_borda[i];
            n->anim_opac = e->opac; n->anim_opaco0 = e->opaco0;
            n->anim_gen = m->ger_estilo;
        }
        /* os valores de agora (para saber se mudaram) */
        uint32_t cor_ant = e->cor, fundo_ant = e->fundo, borda_ant[4];
        uint8_t opac_ant = e->opac, opaco0_ant = e->opaco0;
        for (int i = 0; i < 4; i++) borda_ant[i] = e->cor_borda[i];
        /* volta à base */
        e->cor = n->anim_cor; e->fundo = n->anim_fundo;
        for (int i = 0; i < 4; i++) e->cor_borda[i] = n->anim_borda[i];
        e->opac = n->anim_opac; e->opaco0 = n->anim_opaco0;
        /* o instante da animação */
        int dur = tempo_css_ms(e->an_dur);
        int delay = tempo_css_ms(e->an_delay);
        int iter = 1;
        bool infinito = false;
        if (e->an_iter) {
            if (igual(e->an_iter, "infinite")) infinito = true;
            else {
                int u; int x = num100(e->an_iter, (int)tam_texto(e->an_iter), &u);
                iter = u ? x / 100 : 1;
                if (iter < 1) iter = 1;
            }
        }
        bool frente = e->an_preenche && (igual(e->an_preenche, "forwards") || igual(e->an_preenche, "both"));
        bool tras = e->an_preenche && (igual(e->an_preenche, "backwards") || igual(e->an_preenche, "both"));
        long t = (long)ms - delay;
        int prog = -1;                     /* -1 = a animação não está a valer */
        if (dur > 0) {
            if (t < 0) { if (tras) prog = 0; }
            else {
                long it = t / dur, resto = t % dur;
                if (!infinito && it >= iter) { if (frente) prog = 10000; }
                else prog = (int)(resto * 10000 / dur);
            }
        }
        if (prog >= 0) anim_interpola(a, prog, n, e);
        /* mudou? */
        if (e->cor != cor_ant || e->fundo != fundo_ant || e->opac != opac_ant || e->opaco0 != opaco0_ant) mudou = true;
        for (int i = 0; i < 4; i++) if (e->cor_borda[i] != borda_ant[i]) mudou = true;
    }
    return mudou;
}

/* ====================================================== transições: a máquina
 * A lista das transições a correr vive no motor: cada entrada é uma
 * propriedade de um nó, com o valor de onde se sai e o valor para onde se
 * vai. O relógio é o mesmo das animações: quem chama motor_tick dá o
 * instante. */

/* Quantas transições podem estar a correr ao mesmo tempo (a lista é
 * pequena de propósito: o motor tem memória contada). */
#define TRANS_LIMITE 64

/* As curvas de aceleração (as cubic-bezier do CSS): y em 1/10000, de 5% em
 * 5% (a straight line é o linear). */
static const int16_t curvas_cv[CV_N][21] = {
    {0, 500, 1000, 1500, 2000, 2500, 3000, 3500, 4000, 4500, 5000, 5500, 6000, 6500, 7000, 7500, 8000, 8500, 9000, 9500, 10000},
    {0, 330, 948, 1855, 2952, 4085, 5133, 6048, 6825, 7479, 8024, 8478, 8852, 9159, 9408, 9605, 9756, 9868, 9943, 9986, 10000},
    {0, 45, 170, 366, 623, 935, 1296, 1702, 2149, 2633, 3154, 3707, 4291, 4905, 5548, 6219, 6916, 7641, 8394, 9178, 10000},
    {0, 822, 1606, 2359, 3084, 3781, 4452, 5095, 5709, 6293, 6846, 7367, 7851, 8298, 8704, 9065, 9377, 9634, 9830, 9955, 10000},
    {0, 48, 197, 452, 817, 1292, 1874, 2555, 3319, 4143, 5000, 5857, 6681, 7445, 8126, 8708, 9183, 9548, 9803, 9952, 10000},
};

/* A curva de aceleração: p (0..10000) devolve o quanto já foi (0..10000). */
static int trans_ease(int ease, int p)
{
    if (ease < 0 || ease >= CV_N) return p;
    if (p <= 0) return 0;
    if (p >= 10000) return 10000;
    int i = p / 500, f = p - i * 500;
    int y0 = curvas_cv[ease][i], y1 = curvas_cv[ease][i + 1];
    return y0 + (y1 - y0) * f / 500;
}

/* As propriedades que "transition: all" cobre. */
static const int props_todas[] = { PR_COLOR, PR_BGCOLOR, PR_BCOLOR, PR_OPACITY, PR_WIDTH, PR_HEIGHT, PR_MARGIN, PR_PADDING, 0 };

/* A medida pode ser interpolada? (auto, none, max-content... não) */
static bool med_ok(int u)
{
    return u == U_PX || u == U_EM || u == U_REM || u == U_PCT || u == U_VW || u == U_VH || u == U_CALC;
}

/* O valor de uma propriedade, em casas. -1 marca "não se pode interpolar"
 * (fundo transparente, borda transparente). */
static void trans_ler(no_m *n, int prop, int32_t *v)
{
    memset(v, 0, TRANS_V * sizeof(int32_t));
    estilo_t *e = &n->e;
    switch (prop) {
    case PR_COLOR: v[0] = (int32_t)e->cor; break;
    case PR_BGCOLOR: v[0] = e->fundo ? (int32_t)(e->fundo & 0xFFFFFF) : -1; break;
    case PR_BCOLOR: for (int i = 0; i < 4; i++) v[i] = e->cor_borda[i] > 1 ? (int32_t)(e->cor_borda[i] & 0xFFFFFF) : -1; break;
    case PR_BTC: v[0] = e->cor_borda[0] > 1 ? (int32_t)(e->cor_borda[0] & 0xFFFFFF) : -1; break;
    case PR_BRC: v[0] = e->cor_borda[1] > 1 ? (int32_t)(e->cor_borda[1] & 0xFFFFFF) : -1; break;
    case PR_BBC: v[0] = e->cor_borda[2] > 1 ? (int32_t)(e->cor_borda[2] & 0xFFFFFF) : -1; break;
    case PR_BLC: v[0] = e->cor_borda[3] > 1 ? (int32_t)(e->cor_borda[3] & 0xFFFFFF) : -1; break;
    case PR_OPACITY: v[0] = e->opac * 100 / 255; break;
    case PR_WIDTH: v[0] = e->larg.v; v[1] = e->larg.u; break;
    case PR_HEIGHT: v[0] = e->alt.v; v[1] = e->alt.u; break;
    case PR_MARGIN: for (int i = 0; i < 4; i++) { v[i] = e->marg[i].v; v[4 + i] = e->marg[i].u; } break;
    case PR_PADDING: for (int i = 0; i < 4; i++) { v[i] = e->pad[i].v; v[4 + i] = e->pad[i].u; } break;
    case PR_MT: case PR_MR: case PR_MB: case PR_ML: { int i = prop - PR_MT; v[0] = e->marg[i].v; v[1] = e->marg[i].u; } break;
    case PR_PT: case PR_PR: case PR_PB: case PR_PL: { int i = prop - PR_PT; v[0] = e->pad[i].v; v[1] = e->pad[i].u; } break;
    }
}

/* Escreve o valor no estilo do nó. */
static void trans_escrever(no_m *n, int prop, const int32_t *v)
{
    estilo_t *e = &n->e;
    switch (prop) {
    case PR_COLOR: e->cor = (uint32_t)v[0] & 0xFFFFFF; break;
    case PR_BGCOLOR: e->fundo = 0xFF000000u | ((uint32_t)v[0] & 0xFFFFFF); break;
    case PR_BCOLOR: for (int i = 0; i < 4; i++) e->cor_borda[i] = 0xFF000000u | ((uint32_t)v[i] & 0xFFFFFF); break;
    case PR_BTC: e->cor_borda[0] = 0xFF000000u | ((uint32_t)v[0] & 0xFFFFFF); break;
    case PR_BRC: e->cor_borda[1] = 0xFF000000u | ((uint32_t)v[0] & 0xFFFFFF); break;
    case PR_BBC: e->cor_borda[2] = 0xFF000000u | ((uint32_t)v[0] & 0xFFFFFF); break;
    case PR_BLC: e->cor_borda[3] = 0xFF000000u | ((uint32_t)v[0] & 0xFFFFFF); break;
    case PR_OPACITY: {
        int x = v[0];
        if (x < 0) x = 0;
        if (x > 100) x = 100;
        e->opac = (uint8_t)(x * 255 / 100);
        e->opaco0 = (uint8_t)(x <= 0);
        break;
    }
    case PR_WIDTH: e->larg.v = v[0]; e->larg.u = (uint8_t)v[1]; break;
    case PR_HEIGHT: e->alt.v = v[0]; e->alt.u = (uint8_t)v[1]; break;
    case PR_MARGIN: for (int i = 0; i < 4; i++) { e->marg[i].v = v[i]; e->marg[i].u = (uint8_t)v[4 + i]; } break;
    case PR_PADDING: for (int i = 0; i < 4; i++) { e->pad[i].v = v[i]; e->pad[i].u = (uint8_t)v[4 + i]; } break;
    case PR_MT: case PR_MR: case PR_MB: case PR_ML: { int i = prop - PR_MT; e->marg[i].v = v[0]; e->marg[i].u = (uint8_t)v[1]; } break;
    case PR_PT: case PR_PR: case PR_PB: case PR_PL: { int i = prop - PR_PT; e->pad[i].v = v[0]; e->pad[i].u = (uint8_t)v[1]; } break;
    }
}

/* Os dois valores são iguais? */
static bool trans_igual(int tipo, const int32_t *a, const int32_t *b)
{
    switch (tipo) {
    case TV_COR: return a[0] == b[0];
    case TV_COR4: for (int i = 0; i < 4; i++) if (a[i] != b[i]) return false; return true;
    case TV_NUM: return a[0] == b[0];
    case TV_MED: return a[0] == b[0] && a[1] == b[1];
    case TV_MED4:
        for (int i = 0; i < 4; i++) if (a[i] != b[i] || a[4 + i] != b[4 + i]) return false;
        return true;
    }
    return true;
}

/* Dá para interpolar estes dois valores? (se não, o valor salta) */
static bool trans_pode(int tipo, const int32_t *a, const int32_t *b)
{
    switch (tipo) {
    case TV_COR: return a[0] >= 0 && b[0] >= 0;
    case TV_COR4:
        for (int i = 0; i < 4; i++) if (a[i] < 0 || b[i] < 0) return false;
        return true;
    case TV_NUM: return true;
    case TV_MED: return a[1] == b[1] && med_ok(a[1]);
    case TV_MED4:
        for (int i = 0; i < 4; i++) if (a[4 + i] != b[4 + i] || !med_ok(a[4 + i])) return false;
        return true;
    }
    return false;
}

/* A mistura dos dois valores (f = 0..10000). */
static void trans_mistura(int tipo, const int32_t *a, const int32_t *b, int f, int32_t *r)
{
    memset(r, 0, TRANS_V * sizeof(int32_t));
    switch (tipo) {
    case TV_COR: r[0] = (int32_t)anim_mistura_cor((uint32_t)a[0], (uint32_t)b[0], f); break;
    case TV_COR4:
        for (int i = 0; i < 4; i++) r[i] = (int32_t)anim_mistura_cor((uint32_t)a[i], (uint32_t)b[i], f);
        break;
    case TV_NUM: r[0] = a[0] + (int32_t)((long)(b[0] - a[0]) * f / 10000); break;
    case TV_MED:
        r[0] = a[0] + (int32_t)((long)(b[0] - a[0]) * f / 10000);
        r[1] = a[1];
        break;
    case TV_MED4:
        for (int i = 0; i < 4; i++) {
            r[i] = a[i] + (int32_t)((long)(b[i] - a[i]) * f / 10000);
            r[4 + i] = a[4 + i];
        }
        break;
    }
}

/* A propriedade muda a caixa (então o layout tem de se refazer)? */
static bool trans_geom(int prop)
{
    switch (prop) {
    case PR_WIDTH: case PR_HEIGHT: case PR_MARGIN: case PR_PADDING:
    case PR_MT: case PR_MR: case PR_MB: case PR_ML:
    case PR_PT: case PR_PR: case PR_PB: case PR_PL: return true;
    }
    return false;
}

static trans_m *trans_acha(motor_t *m, no_m *n, int prop)
{
    for (int i = 0; i < m->n_trans; i++)
        if (m->trans[i].no == n && m->trans[i].prop == prop) return &m->trans[i];
    return NULL;
}

static trans_m *trans_cria(motor_t *m, no_m *n, int prop)
{
    if (m->n_trans >= TRANS_LIMITE) return NULL;
    if (!crescer_v(m, (void **)&m->trans, &m->cap_trans, m->n_trans + 1, sizeof(trans_m))) return NULL;
    trans_m *t = &m->trans[m->n_trans++];
    memset(t, 0, sizeof *t);
    t->no = n;
    t->prop = (uint8_t)prop;
    return t;
}

/* Quanto da transição já passou (0..10000). */
static int trans_progresso(trans_m *t, unsigned ms)
{
    if (!t->ativo) return 10000;
    long d = (long)ms - (long)t->inicio - (long)t->delay;
    if (d <= 0) return 0;
    if (!t->dur) return 10000;
    if (d >= t->dur) return 10000;
    return (int)(d * 10000 / t->dur);
}

/* O valor que a transição tem no instante dado. */
static void trans_valor(trans_m *t, unsigned ms, int32_t *v)
{
    int p = trans_progresso(t, ms);
    if (p >= 10000) { memcpy(v, t->para, TRANS_V * sizeof(int32_t)); return; }
    if (p <= 0) { memcpy(v, t->de, TRANS_V * sizeof(int32_t)); return; }
    trans_mistura(trans_tipo(t->prop), t->de, t->para, trans_ease(t->ease, p), v);
}

/* Depois da cascata: se o valor calculado de uma propriedade com transição
 * mudou, a transição começa (do valor que está no ecrã para o novo). */
static void trans_detetar(motor_t *m, unsigned ms)
{
    for (no_m *n = m->raiz; n; n = proximo_no(n)) {
        if (n->texto) continue;
        for (int i = 0; i < n->e.n_tr; i++) {
            int prop = n->e.tr[i].prop;
            const int *lista = (prop == PR_TODAS) ? props_todas : &prop;
            for (int k = 0; lista[k]; k++) {
                int p2 = lista[k];
                int tipo = trans_tipo(p2);
                if (tipo == TV_NADA) continue;
                int32_t alvo[TRANS_V];
                trans_ler(n, p2, alvo);
                trans_m *t = trans_acha(m, n, p2);
                if (!t) {
                    t = trans_cria(m, n, p2);
                    if (!t) break;
                    memcpy(t->para, alvo, TRANS_V * sizeof(int32_t));
                    continue;
                }
                if (trans_igual(tipo, t->para, alvo)) continue;   /* não mudou */
                if (!trans_pode(tipo, t->para, alvo)) {
                    /* não dá para interpolar: o valor salta */
                    memcpy(t->para, alvo, TRANS_V * sizeof(int32_t));
                    t->ativo = 0;
                    continue;
                }
                int32_t de[TRANS_V];
                if (!m->tick_ativo) {
                    /* sem relógio não há transição: o valor salta */
                    memcpy(t->para, alvo, TRANS_V * sizeof(int32_t));
                    t->ativo = 0;
                    continue;
                }
                if (t->ativo) trans_valor(t, ms, de);              /* o valor no ecrã */
                else memcpy(de, t->para, TRANS_V * sizeof(int32_t));
                memcpy(t->de, de, TRANS_V * sizeof(int32_t));
                memcpy(t->para, alvo, TRANS_V * sizeof(int32_t));
                t->dur = n->e.tr[i].dur;
                t->delay = n->e.tr[i].delay;
                t->ease = n->e.tr[i].ease;
                t->inicio = ms;
                t->ativo = 1;
            }
        }
    }
}

/* Escreve no estilo de cada nó o valor da transição em curso. Devolve true
 * se alguma coisa mudou; em *geom diz se o layout tem de se refazer. */
static bool trans_aplicar(motor_t *m, unsigned ms, bool *geom)
{
    bool mudou = false;
    for (int i = 0; i < m->n_trans; i++) {
        trans_m *t = &m->trans[i];
        if (!t->ativo) continue;
        int p = trans_progresso(t, ms);
        int32_t v[TRANS_V];
        trans_valor(t, ms, v);
        if (p >= 10000) t->ativo = 0;    /* a transição acabou */
        int tipo = trans_tipo(t->prop);
        int32_t antes[TRANS_V];
        trans_ler(t->no, t->prop, antes);
        if (trans_igual(tipo, antes, v)) continue;
        trans_escrever(t->no, t->prop, v);
        mudou = true;
        if (trans_geom(t->prop)) *geom = true;
    }
    return mudou;
}

/* Depois da animação, as cores dos comandos de pintura têm de acompanhar o
 * estilo novo (sem refazer a lista de pintura toda). */
static void anim_cmds(motor_t *m)
{
    for (int i = 0; i < m->n_cmds; i++) {
        cmd_t *c = &m->cmds[i];
        if (!c->no) continue;
        if (c->tipo == C_GRUPO || c->tipo == C_GRUPO_FIM) { c->alfa = c->no->e.opac; continue; }
        if (c->fonte == 1) c->cor = c->no->e.fundo;
        else if (c->fonte == 2) {
            for (int k = 0; k < 4; k++) c->bc[k] = c->no->e.cor_borda[k] ? c->no->e.cor_borda[k] : (0xFF000000u | c->no->e.cor);
        } else if (c->fonte == 3) c->cor = c->no->e.cor;
    }
}

static int ua_fim;   /* regras [0, ua_fim) são da folha padrão */

static void presentacionais(motor_t *m, no_m *n)
{
    estilo_t *e = &n->e;
    const char *v;
    medida_t md;
    if ((v = atributo_m(n, "bgcolor"))) { uint32_t c; if (ler_cor(v, (int)tam_texto(v), &c, 0)) e->fundo = c | 0xFF000000u; }
    if (igual(n->tag, "font") && (v = atributo_m(n, "color"))) { uint32_t c; if (ler_cor(v, (int)tam_texto(v), &c, 0)) e->cor = c & 0xFFFFFF; }
    if ((v = atributo_m(n, "width")) && ler_medida_m(v, (int)tam_texto(v), &md) && !igual(n->tag, "input")) e->larg = md;
    if ((v = atributo_m(n, "height")) && ler_medida_m(v, (int)tam_texto(v), &md) && !igual(n->tag, "input")) e->alt = md;
    if ((v = atributo_m(n, "align"))) {
        if (igual(n->tag, "table") || igual(n->tag, "img")) {
            if (igual(v, "center")) { e->marg[1].u = e->marg[3].u = U_AUTO; }
            else if (igual(v, "left")) e->flutua = 1; else if (igual(v, "right")) e->flutua = 2;
        } else e->alinha = igual(v, "center") || igual(v, "middle") ? 1 : igual(v, "right") ? 2 : 0;
    }
    if (igual(n->tag, "table") && (v = atributo_m(n, "border")) && v[0] && v[0] != '0') for (int i = 0; i < 4; i++) { e->borda[i] = 1; e->cor_borda[i] = 0xFF808080u; }
    if ((igual(n->tag, "td") || igual(n->tag, "th"))) {
        no_m *t = n->pai; while (t && !igual(t->tag, "table")) t = t->pai;
        if (t && (v = atributo_m(t, "border")) && v[0] && v[0] != '0') for (int i = 0; i < 4; i++) { e->borda[i] = 1; e->cor_borda[i] = 0xFF808080u; }
        if (t && (v = atributo_m(t, "cellpadding"))) { int u; int x = num100(v, (int)tam_texto(v), &u) / 100; if (u) for (int i = 0; i < 4; i++) { e->pad[i].u = U_PX; e->pad[i].v = x; } }
        if ((v = atributo_m(n, "valign"))) e->vert = igual(v, "top") ? 2 : igual(v, "bottom") ? 3 : 1;
        if ((v = atributo_m(n, "nowrap"))) e->branco = 2;
    }
    if (igual(n->tag, "font") && (v = atributo_m(n, "size"))) {
        int u; int x = num100(v, (int)tam_texto(v), &u) / 100;
        static const int t[] = { 10, 13, 16, 18, 24, 32, 48 };
        if (v[0] == '+' || v[0] == '-') x += 3;
        if (u) e->tam = (int16_t)ZPX(t[x < 1 ? 0 : x > 7 ? 6 : x - 1]);
    }
    (void)m;
}

static void estilizar(motor_t *m, no_m *n)
{
    no_m *pn = n->pai;
    const estilo_t *pe = pn ? &pn->e : NULL;
    estilo_inicial(&n->e, pe);
    if (n->cap_vars) memset(n->vars, 0, sizeof(var_m_t) * (size_t)n->cap_vars);   /* la cascada se rehace entera (D680) */
    n->n_vars = 0;
    if (n->texto) {
        n->e.display = n->texto == 2 ? D_NONE : D_INLINE;
        /* el texto suelto de un <details> cerrado tampoco se ve, solo el <summary> (D680) */
        n->txt_oculto = pn && igual(pn->tag, "details") && !atributo_m(pn, "open");
        if (n->txt_oculto) n->e.display = D_NONE;
        return;
    }
    if (!pn || igual(n->tag, "#anon")) {
        n->e.display = D_BLOCK;
        /* el bloque anónimo que envuelve el texto suelto de un <details> cerrado no se ve, salvo que lleve
         * dentro el <summary> (D680; normalizar() mete ahí el texto que va al lado del <summary>) */
        if (pn && igual(pn->tag, "details") && !atributo_m(pn, "open")) {
            bool sum = false;
            for (no_m *q = n->filho; q && !sum; q = q->prox) sum = !q->texto && igual(q->tag, "summary");
            if (!sum) n->e.display = D_NONE;
        }
        return;
    }
    if (igual(n->tag, "#linha")) { n->e.display = D_ROW; return; }
    static achado_t ach[4096];
    static achado_t achps[2][64]; int nps[2] = { 0, 0 };
    int na = 0;
    /* regras candidatas: los baldes de su id, de cada clase (Tailwind pone 20 o más por elemento; antes se
     * miraban 12 y las reglas de las demás clases se perdían), de la etiqueta y de cada atributo (D680) */
    int *listas[64]; int tams[64]; int nl = 0;
    char ch[80];
    balde_t *b;
    if (n->id && tam_texto(n->id) < 77) { formatar_texto(ch, sizeof ch, "#%s", n->id); if ((b = balde(m, ch, false))) { listas[nl] = b->regras; tams[nl++] = b->n; } }
    if (n->classe) {
        for (const char *p = n->classe; *p && nl < 48;) {
            while (*p && eh_esp(*p)) p++;
            const char *i = p;
            while (*p && !eh_esp(*p)) p++;
            if (p > i && p - i < 78) {
                ch[0] = '.'; memcpy(ch + 1, i, (size_t)(p - i)); ch[p - i + 1] = 0;
                if ((b = balde(m, ch, false))) { listas[nl] = b->regras; tams[nl++] = b->n; }
            }
        }
    }
    if ((b = balde(m, n->tag, false))) { listas[nl] = b->regras; tams[nl++] = b->n; }
    for (atr_t *a = n->atr; a && nl < 62; a = a->prox) {
        int ta = (int)tam_texto(a->nome);
        if (ta < 1 || ta > 76) continue;
        ch[0] = '['; memcpy(ch + 1, a->nome, (size_t)ta + 1);
        if ((b = balde(m, ch, false))) { listas[nl] = b->regras; tams[nl++] = b->n; }
    }
    listas[nl] = m->univ; tams[nl++] = m->n_univ;
    for (int l = 0; l < nl; l++)
        for (int k = 0; k < tams[l]; k++) {
            regra_m *r = &m->regras[listas[l][k]];
            cont_cand++;
            uint8_t ps = r->sel.c[0].pseudo;
            if (ps) r->sel.c[0].pseudo = 0;
            bool bate = bate_de(&r->sel, 0, n);
            r->sel.c[0].pseudo = ps;
            if (!bate) continue;
            cont_bate++; cont_decl += (unsigned)r->nd;
            if (ps) {
                for (int d = 0; d < r->nd && nps[ps - 1] < 64; d++) {
                    achado_t *a = &achps[ps - 1][nps[ps - 1]++];
                    a->d = &r->d[d]; a->espec = (r->ordem < ua_fim ? 0 : 2000000 + (r->camada ? 0 : 500000)) + r->sel.espec; a->ordem = r->ordem;
                }
                continue;
            }
            int origem = r->ordem < ua_fim ? 0 : 1;
            int espec = origem * 2000000 + (origem && !r->camada ? 500000 : 0) + r->sel.espec;
            for (int d = 0; d < r->nd && na < 4096; d++) {
                if (r->d[d].prop == PR_CUSTOM) { var_por(m, n, &r->d[d], espec, r->ordem); continue; }   /* no ocupan sitio en ach */
                ach[na].d = &r->d[d];
                ach[na].espec = espec;
                ach[na].ordem = r->ordem;
                na++;
            }
        }
    const char *st = atributo_m(n, "style");
    static decl_t inl[64];
    if (st) {
        int k = ler_decls(m, st, (int)tam_texto(st), inl, 64);
        for (int d = 0; d < k && na < 4096; d++) {
            if (inl[d].prop == PR_CUSTOM) {   /* inl se reusa en el nodo siguiente: la variable lleva su propia copia */
                decl_t *c = m_novo(m, sizeof(decl_t));
                if (c) { *c = inl[d]; var_por(m, n, c, 3000000, 1 << 30); }
                continue;
            }
            ach[na].d = &inl[d]; ach[na].espec = 3000000; ach[na].ordem = 1 << 30; na++;
        }
    }
    /* ordena (estável) */
    for (int i = 1; i < na; i++) {
        achado_t x = ach[i]; int j = i - 1;
        while (j >= 0 && comparar_achado(&ach[j], &x) > 0) { ach[j + 1] = ach[j]; j--; }
        ach[j + 1] = x;
    }
    /* UA primeiro, depois atributos de apresentação, depois autor */
    int i = 0;
    for (; i < na && ach[i].espec < 2000000 && !ach[i].d->importante; i++) {
        if (ach[i].d->prop == PR_FSIZE || ach[i].d->prop == PR_FONT) aplicar(m, n, ach[i].d->prop, ach[i].d->valor, pe);
    }
    presentacionais(m, n);
    bool e_raiz = igual(n->tag, "html");
    if (e_raiz) rem_px = ZBASE;     /* o rem da própria raiz é o tamanho inicial */
    for (int q = i; q < na; q++) if (ach[q].d->prop == PR_FSIZE || ach[q].d->prop == PR_FONT) aplicar(m, n, ach[q].d->prop, ach[q].d->valor, pe);
    if (e_raiz) rem_px = n->e.tam > 0 ? n->e.tam : ZBASE;   /* html{font-size:62.5%}: 1rem = 10px */
    bool autor_caixa = false, autor_raio = false;
    for (int q = 0; q < na; q++) {
        if (q == i) presentacionais(m, n);
        int p = ach[q].d->prop;
        if (m->sem_esconder && ach[q].espec >= 2000000 && ((p == PR_DISPLAY && strstr_m(ach[q].d->valor, "none")) ||
            (p == PR_VISIBILITY && strstr_m(ach[q].d->valor, "hidden")) || (p == PR_OPACITY && ach[q].d->valor[0] == '0'))) continue;
        if (p != PR_FSIZE && p != PR_CUSTOM && p != PR_FONT) aplicar(m, n, p, ach[q].d->valor, pe);
        if (ach[q].espec >= 2000000) {
            if (p == PR_RADIUS) autor_raio = true;
            else if (p == PR_BG || p == PR_BGCOLOR || p == PR_BGIMAGE || (p >= PR_BORDER && p <= PR_BSTYLE)) autor_caixa = true;
        }
    }
    if (i == na) presentacionais(m, n);
    estilo_t *e = &n->e;
    /* um controlo a que o autor dá fundo ou borda perde o aspeto nativo: os cantos
     * redondos da folha do motor só ficam se o autor não tocar na caixa (D271) */
    if (autor_caixa && !autor_raio && (igual(n->tag, "input") || igual(n->tag, "button") || igual(n->tag, "select") || igual(n->tag, "textarea"))) {
        const char *tp = atributo_m(n, "type");
        if (!(tp && igual(tp, "radio"))) e->raio = 0;
    }
    /* "blockification" (CSS Display 3, 2.7): float, absoluto e filho de flex/grid viram bloco */
    const estilo_t *pc = pe;      /* o contentor de verdade: salta os antepassados com display: contents */
    for (no_m *q = pn; q && q->e.display == D_CONTENTS && q->pai; q = q->pai) pc = &q->pai->e;
    bool item = pc && (pc->display == D_FLEX || pc->display == D_IFLEX || pc->display == D_GRID);
    if (e->flutua || e->position == P_ABSOLUTE || e->position == P_FIXED || item) {
        if (e->display == D_INLINE || e->display == D_IBLOCK || e->display == D_ROW || e->display == D_CELL) e->display = D_BLOCK;
        else if (e->display == D_IFLEX) e->display = D_FLEX;
    }
    if (igual(n->tag, "html") || igual(n->tag, "body")) { if (e->display != D_NONE && e->display != D_FLEX && e->display != D_GRID) e->display = D_BLOCK; }
    if (e->display == D_LIST && !e->lista && !atributo_m(n, "style") && pe && pe->lista) e->lista = pe->lista;
    if (pn && igual(pn->tag, "details") && !atributo_m(pn, "open") && !igual(n->tag, "summary")) e->display = D_NONE;
    /* o conteúdo alternativo de <video>, <audio>, <canvas> e <iframe> não se pinta (D271) */
    if (pn && (igual(pn->tag, "video") || igual(pn->tag, "audio") || igual(pn->tag, "canvas") || igual(pn->tag, "iframe"))) e->display = D_NONE;
    /* ::before e ::after viram filhos gerados */
    for (int k = 0; k < 2; k++) {
        if (!nps[k] && !n->ps[k]) continue;
        no_m *g = n->ps[k];
        if (!g) {
            g = m_novo(m, sizeof(no_m));
            if (!g) continue;
            copia_texto(g->tag, k ? "::after" : "::before", sizeof g->tag);
            g->pseudo = 1; g->img = -1; g->alvo = -1; g->max_c = g->min_c = -1; g->bg_img = -1;
            g->pai = n;
            dom_gerado(g);   /* ::before/::after não são elementos do DOM (D161) */
            if (k == 0) { g->prox = n->filho; if (n->filho) n->filho->ant = g; else n->ult = g; n->filho = g; }
            else { g->ant = n->ult; if (n->ult) n->ult->prox = g; else n->filho = g; n->ult = g; }
            n->ps[k] = g;
        }
        estilo_inicial(&g->e, e);
        for (int i = 1; i < nps[k]; i++) { achado_t x = achps[k][i]; int j = i - 1; while (j >= 0 && comparar_achado(&achps[k][j], &x) > 0) { achps[k][j + 1] = achps[k][j]; j--; } achps[k][j + 1] = x; }
        for (int i = 0; i < nps[k]; i++) if (achps[k][i].d->prop == PR_FSIZE) aplicar(m, g, PR_FSIZE, achps[k][i].d->valor, e);
        for (int i = 0; i < nps[k]; i++) if (achps[k][i].d->prop != PR_FSIZE && achps[k][i].d->prop != PR_CUSTOM) aplicar(m, g, achps[k][i].d->prop, achps[k][i].d->valor, e);
        const char *ct = g->e.conteudo;
        if (!nps[k] || !ct || igual(ct, "none") || igual(ct, "normal")) { g->e.display = D_NONE; continue; }
        if (g->e.flutua || g->e.position == P_ABSOLUTE || g->e.position == P_FIXED || e->display == D_FLEX || e->display == D_IFLEX || e->display == D_GRID) {
            if (g->e.display == D_INLINE || g->e.display == D_IBLOCK) g->e.display = D_BLOCK;
            else if (g->e.display == D_IFLEX) g->e.display = D_FLEX;
        }
        /* texto: 'abc', "abc", attr(x); o resto (counter, url, ícones de fonte) é ignorado */
        char buf[128]; int bk = 0;
        for (const char *q = ct; *q && bk < 120;) {
            if (*q == '"' || *q == '\'') {
                char aspa = *q++;
                while (*q && *q != aspa && bk < 120) {
                    if (*q == '\\' && q[1]) {   /* \201C, \a etc. */
                        q++;
                        unsigned cp = 0; int dg = 0;
                        while (dg < 6 && ((*q >= '0' && *q <= '9') || ((*q | 32) >= 'a' && (*q | 32) <= 'f'))) { cp = cp * 16 + (unsigned)(eh_dig(*q) ? *q - '0' : (*q | 32) - 'a' + 10); q++; dg++; }
                        if (*q == ' ' && dg) q++;
                        if (!dg) cp = (uint8_t)*q++;
                        if (cp >= 32 && bk < 116) bk += utf8_por(buf + bk, cp);
                        continue;
                    }
                    buf[bk++] = *q++;
                }
                if (*q) q++;
            } else if (igual_n(q, "attr(", 5)) {
                q += 5; const char *a0 = q; while (*q && *q != ')') q++;
                char nm[32]; int tn = (int)(q - a0) < 31 ? (int)(q - a0) : 31; memcpy(nm, a0, (size_t)tn); nm[tn] = 0;
                const char *av = atributo_m(n, nm);
                while (av && *av && bk < 120) buf[bk++] = *av++;
                if (*q) q++;
            } else q++;
        }
        buf[bk] = 0;
        if (!g->filho && bk) {
            no_m *t = m_novo(m, sizeof(no_m));
            if (t) { t->texto = 1; t->pai = g; t->img = -1; t->alvo = -1; t->bg_img = -1; g->filho = g->ult = t; dom_gerado(t); }
        }
        if (g->filho) { g->filho->t = m_dup(m, buf, bk); g->filho->nt = bk; g->filho->e.display = bk ? D_INLINE : D_NONE; }
    }
}

/* <video src> o el src de su primer <source> (D276), o NULL */
static const char *video_src_de(no_m *q)
{
    const char *src = atributo_m(q, "src");
    for (no_m *s = q->filho; !src && s; s = s->prox) if (!s->texto && igual(s->tag, "source")) src = atributo_m(s, "src");
    return src && src[0] && !comeca_com(src, "data:") ? src : NULL;
}

/* El hueco de imgs ("video:" + URL) de un <video>, o -1 */
static int video_slot(motor_t *m, no_m *q)
{
    const char *src = video_src_de(q);
    if (!src) return -1;
    char v[640];
    copia_texto(v, "video:", sizeof v);
    juntar(m->url, src, v + 6, (int)sizeof v - 6);
    for (int i = 0; i < m->n_imgs; i++) if (m->imgs[i].url && igual(m->imgs[i].url, v)) return i;
    return -1;
}

static int imagem_idx(motor_t *m, const char *url)
{
    for (int i = 0; i < m->n_imgs; i++) if (igual(m->imgs[i].url, url)) return i;
    if (m->n_imgs >= MAX_IMGS_M) return -1;
    m->imgs[m->n_imgs].url = m_dup(m, url, (int)tam_texto(url));
    return m->n_imgs++;
}

static int url_img(motor_t *m, const char *rel)
{
    if (!rel) return -1;
    if (comeca_com(rel, "data:")) return imagem_idx(m, rel);
    char u[600]; juntar(m->url, rel, u, sizeof u);
    return imagem_idx(m, u);
}
static void estilizar_tudo(motor_t *m, no_m *n)
{
    for (; n; n = n->prox) {
        if (n->pseudo) { n->bg_img = url_img(m, n->e.bg_url); n->mask_img = url_img(m, n->e.mask_url); if (n->bg_img >= 0) m->imgs[n->bg_img].prio = 1; continue; }
        estilizar(m, n);
        n->bg_img = -1; n->mask_img = -1;
        if (!n->texto) {
            n->bg_img = url_img(m, n->e.bg_url); n->mask_img = url_img(m, n->e.mask_url);
            if (n->bg_img >= 0) m->imgs[n->bg_img].prio = 1;   /* los fondos de CSS (cabeceras, iconos) se bajan antes que las fotos */
        }
        if (n->e.display == D_NONE) continue;
        if (n->filho) estilizar_tudo(m, n->filho);
    }
}

/* Textos soltos dentro de flex/grid/tabela viram um bloco anônimo; células
 * soltas ganham uma linha. */
/* Mete os irmãos [ini, fim) de n num nó anónimo com esse display. */
static no_m *embrulhar(motor_t *m, no_m *n, no_m *ini, no_m *fim, uint8_t display)
{
    no_m *a = m_novo(m, sizeof(no_m));
    if (!a) return NULL;
    copia_texto(a->tag, "#anon", sizeof a->tag);
    a->img = -1; a->alvo = -1; a->max_c = a->min_c = -1; a->bg_img = -1; a->mask_img = -1;
    estilo_inicial(&a->e, &n->e);
    a->e.display = display;
    a->pai = n;
    dom_gerado(a);
    a->ant = ini->ant; a->prox = fim;
    if (ini->ant) ini->ant->prox = a; else n->filho = a;
    if (fim) fim->ant = a; else n->ult = a;
    a->filho = ini; ini->ant = NULL;
    no_m *u = ini;
    while (u->prox != fim) { u->pai = a; u = u->prox; }
    u->pai = a; u->prox = NULL;
    a->ult = u;
    return a;
}

static void normalizar(motor_t *m, no_m *n)
{
    for (no_m *c = n->filho; c; c = c->prox) if (!c->texto && c->e.display != D_NONE) normalizar(m, c);
    uint8_t d = n->e.display;
    if (d == D_TABLE || d == D_ROWGROUP) {
        /* D271: células (display: table-cell) soltas numa tabela: uma linha anónima por cada série */
        for (no_m *c = n->filho; c;) {
            if (c->texto || c->e.display != D_CELL) { c = c->prox; continue; }
            no_m *fim = c;
            while (fim && (fim->texto || fim->e.display == D_CELL || fim->e.display == D_NONE)) fim = fim->prox;
            no_m *a = embrulhar(m, n, c, fim, D_ROW);
            if (!a) return;
            copia_texto(a->tag, "#linha", sizeof a->tag);     /* a cascata volta a dar-lhe display: table-row */
            c = fim;
        }
        return;
    }
    if (d != D_FLEX && d != D_IFLEX && d != D_GRID) return;
    for (no_m *c = n->filho; c;) {
        if (!(c->texto || c->e.display == D_INLINE)) { c = c->prox; continue; }
        no_m *ini = c, *fim = c;
        bool so_esp = true;
        while (fim && (fim->texto || fim->e.display == D_INLINE)) {
            if (!fim->texto) so_esp = false;
            else for (int i = 0; i < fim->nt; i++) if (!eh_esp(fim->t[i])) { so_esp = false; break; }
            fim = fim->prox;
        }
        if (so_esp) {   /* tira o espaço */
            for (no_m *q = ini; q != fim; q = q->prox) q->e.display = D_NONE, q->texto = q->texto ? 2 : 0;
            c = fim;
            continue;
        }
        if (!ini->texto && ini->prox == fim && ini->e.display == D_INLINE) { ini->e.display = D_BLOCK; c = fim; continue; }
        no_m *a = m_novo(m, sizeof(no_m));
        if (!a) return;
        copia_texto(a->tag, "#anon", sizeof a->tag);
        a->img = -1; a->alvo = -1; a->max_c = a->min_c = -1;
        estilo_inicial(&a->e, &n->e);
        a->e.display = D_BLOCK;
        a->pai = n;
        dom_gerado(a);   /* o bloco anónimo não é um elemento do DOM (D161) */
        a->ant = ini->ant; a->prox = fim;
        if (ini->ant) ini->ant->prox = a; else n->filho = a;
        if (fim) fim->ant = a; else n->ult = a;
        a->filho = ini; ini->ant = NULL;
        no_m *u = ini;
        while (u->prox != fim) { u->pai = a; u = u->prox; }
        u->pai = a; u->prox = NULL;
        a->ult = u;
        c = fim;
    }
}

/* ================================================================ layout */

#define INF 1000000
static motor_t *mo;    /* motor em uso (layout não é reentrante) */

/* a * b / c sem divisão de 64 bits (não há libgcc) */
static int muldiv(int a, int b, int c)
{
    if (!c) return 0;
    int neg = (a < 0) ^ (b < 0) ^ (c < 0);
    uint32_t ua = (uint32_t)(a < 0 ? -a : a), ub = (uint32_t)(b < 0 ? -b : b), uc = (uint32_t)(c < 0 ? -c : c);
    uint64_t p = (uint64_t)ua * ub, q = 0, r = 0;
    for (int i = 63; i >= 0; i--) {
        r = (r << 1) | ((p >> i) & 1);
        if (r >= uc) { r -= uc; q |= (uint64_t)1 << i; }
    }
    if (q > 0x7FFFFFFF) q = 0x7FFFFFFF;
    return neg ? -(int)q : (int)q;
}

static int res_med(const medida_t *v, int base, const estilo_t *e)
{
    switch (v->u) {
    case U_PX: return v->v;
    case U_PCT: return base >= 0 && base < INF ? muldiv(v->v, base, 10000) : -1;
    case U_CALC: return base >= 0 && base < INF ? muldiv(CALC_PCT(v->v), base, 10000) + CALC_PX(v->v) : -1;
    case U_EM: return v->v * e->tam / 100;
    case U_REM: return v->v * rem_px / 100;
    case U_VW: return v->v * mo->vw / 10000;
    case U_VH: return v->v * mo->vh / 10000;
    default: return -1;
    }
}

static fonte_t *fonte_de(const estilo_t *e);
static int altura_linha(const estilo_t *e)
{
    if (e->linha.u == U_AUTO) {   /* normal: métricas da fonte (ascendente + descendente + entrelinha) */
        fonte_t *f = fonte_de(e);
        if (f) { int a = fonte_altura_normal(f, e->tam); if (a > 0) return a; }
        return e->tam * 5 / 4 + 1;
    }
    if (e->linha.u == U_NONE) { int a = e->linha.v * e->tam / 100; return a < e->tam ? e->tam : a; }
    return e->linha.v > 0 ? e->linha.v : e->tam;
}
static inline int larg_letra(const estilo_t *e) { return (e->tam + 1) / 2; }

static bool eh_bloco(uint8_t d) { return d == D_BLOCK || d == D_FLEX || d == D_GRID || d == D_TABLE || d == D_LIST || d == D_ROW || d == D_CELL || d == D_ROWGROUP || d == D_CAPTION; }
static bool eh_atomico(no_m *n)
{
    uint8_t d = n->e.display;
    if (d == D_IBLOCK || d == D_IFLEX) return true;
    if (d == D_INLINE && (igual(n->tag, "img") || igual(n->tag, "input") || igual(n->tag, "button") || igual(n->tag, "select") ||
                          igual(n->tag, "textarea") || igual(n->tag, "video") || igual(n->tag, "iframe") || igual(n->tag, "canvas") || igual(n->tag, "svg"))) return true;
    if (d == D_INLINE && (n->e.fundo || n->e.borda[0] || n->e.borda[3] || n->e.pad[3].v > 0) && !igual(n->tag, "a") ? false : false) return true;
    return false;
}
static bool fora_do_fluxo(no_m *n) { return n->e.position == P_ABSOLUTE || n->e.position == P_FIXED; }

/* fragmentos de linha: texto ou marcador, relativos ao bloco dono */
typedef struct frag {
    no_m *dono, *estilo_de;
    int x, y, l, a;
    const char *t; int nt;
    int alvo;
    struct frag *prox;
} frag_t;

typedef struct { int y0, y1, x0, x1, lado; } flut_t;
typedef struct {
    flut_t f[64]; int n;
} contexto_t;
/* D681: fluxo() pedía un contexto nuevo a la arena en cada bloque y en cada maquetación (unos 500 KB
 * por maquetación en una página de 1200 nodos, que solo se devolvían al cerrar la página). El contexto
 * no sale de fluxo(): al acabar vuelve a esta lista del motor y lo usa el siguiente. */
struct contexto_livre { struct contexto_livre *prox; };

static void por_frag(no_m *dono, frag_t *f);

static int layout_no(no_m *n, int cw, int forca_l, int forca_a);
static void layout_conteudo(no_m *n, int cw, int ch);
static int medir_max(no_m *n);
static int medir_min(no_m *n);

static void caixa_modelo(no_m *n, int cw)
{
    estilo_t *e = &n->e;
    for (int i = 0; i < 4; i++) {
        n->bl[i] = e->borda[i];
        int p = res_med(&e->pad[i], cw, e);
        n->pl[i] = p < 0 ? 0 : p;
    }
    int ml = res_med(&e->marg[3], cw, e), mr = res_med(&e->marg[1], cw, e);
    int mt = res_med(&e->marg[0], cw, e), mb = res_med(&e->marg[2], cw, e);
    n->ml = ml < -INF ? 0 : (e->marg[3].u == U_AUTO ? 0 : ml);
    n->mr = e->marg[1].u == U_AUTO ? 0 : mr;
    n->mt = e->marg[0].u == U_AUTO ? 0 : mt;
    n->mb = e->marg[2].u == U_AUTO ? 0 : mb;
}

static int extra_h(no_m *n) { return n->bl[1] + n->bl[3] + n->pl[1] + n->pl[3]; }
static int extra_v(no_m *n) { return n->bl[0] + n->bl[2] + n->pl[0] + n->pl[2]; }

/* O tamanho pedido da imagem. Os atributos width/height do HTML são a dica
 * de apresentação do autor e mandam sobre o tamanho natural; se só vem um
 * deles, o outro sai da proporção natural da imagem. O CSS width/height
 * manda sobre os atributos (a cascata trata disso: quem manda é e->larg e
 * e->alt, e css_larg/css_alt dizem se foi o CSS a mandar). */
static void tamanho_img(no_m *n, int *l, int *a)
{
    estilo_t *e = &n->e;
    *l = *a = 0;
    /* o tamanho natural (só se a imagem já chegou) */
    int nl = 0, na = 0;
    if (n->img >= 0 && mo->imgs[n->img].svg) { nl = mo->imgs[n->img].nl; na = mo->imgs[n->img].na; }
    else if (n->img >= 0 && img_tem(&mo->imgs[n->img])) { nl = img_nl(&mo->imgs[n->img]); na = img_na(&mo->imgs[n->img]); }
    /* os atributos do HTML (a não ser que o CSS mande na mesma dimensão) */
    const char *v;
    int u;
    int aw = 0, ah = 0;
    if (!e->css_larg && (v = atributo_m(n, "width"))) {
        int x = num100(v, (int)tam_texto(v), &u) / 100;
        if (u && u == (int)tam_texto(v) && x > 0) aw = x;
    }
    if (!e->css_alt && (v = atributo_m(n, "height"))) {
        int x = num100(v, (int)tam_texto(v), &u) / 100;
        if (u && u == (int)tam_texto(v) && x > 0) ah = x;
    }
    if (aw && ah) { *l = aw; *a = ah; return; }
    if (aw) { *l = aw; if (nl > 0 && na > 0) *a = aw * na / nl; return; }
    if (ah) { *a = ah; if (nl > 0 && na > 0) *l = ah * nl / na; return; }
    *l = nl; *a = na;
}

/* tamanho natural de controles e mídia */
static int larg_texto(const estilo_t *e, const char *t, int n);
#define SELECT_SETA 20   /* espaço da seta do <select> (como o Chromium) */
static bool tamanho_natural(no_m *n, int *l, int *a)
{
    estilo_t *e = &n->e;
    if (igual(n->tag, "img")) {
        tamanho_img(n, l, a);
        if (zoom_pct != 100) { *l = ZPX(*l); *a = ZPX(*a); }
        if (!*l && !*a) { const char *alt = atributo_m(n, "alt"); if (alt && alt[0] && n->img < 0) { *l = (int)tam_texto(alt) * larg_letra(e); *a = altura_linha(e); } }
        return true;
    }
    if (igual(n->tag, "svg")) {
        int u; const char *v;
        *l = *a = e->tam;
        if ((v = atributo_m(n, "width"))) { int x = num100(v, (int)tam_texto(v), &u) / 100; if (u && !strstr_m(v, "%")) *l = ZPX(x); }
        if ((v = atributo_m(n, "height"))) { int x = num100(v, (int)tam_texto(v), &u) / 100; if (u && !strstr_m(v, "%")) *a = ZPX(x); }
        return true;
    }
    if (igual(n->tag, "audio")) { *l = ZPX(300); *a = ZPX(54); return true; }
    if (igual(n->tag, "video") || igual(n->tag, "iframe") || igual(n->tag, "canvas") || igual(n->tag, "embed") || igual(n->tag, "object")) {
        int u; const char *v;
        *l = 300; *a = 150;
        if ((v = atributo_m(n, "width"))) { int x = num100(v, (int)tam_texto(v), &u) / 100; if (u) *l = x; }
        if ((v = atributo_m(n, "height"))) { int x = num100(v, (int)tam_texto(v), &u) / 100; if (u) *a = x; }
        *l = ZPX(*l); *a = ZPX(*a);
        return true;
    }
    if (igual(n->tag, "input")) {
        const char *t = atributo_m(n, "type");
        if (t && (igual(t, "checkbox") || igual(t, "radio"))) { *l = ZPX(13); *a = ZPX(13); return true; }
        if (t && (igual(t, "submit") || igual(t, "button") || igual(t, "reset"))) {
            const char *v = atributo_m(n, "value");
            const char *rot = v ? v : (igual(t, "reset") ? "Limpar" : "Enviar");
            *l = larg_texto(e, rot, (int)tam_texto(rot));
            *a = altura_linha(e);
            return true;
        }
        int sz = 20; const char *v = atributo_m(n, "size"); int u;
        if (v) { int x = num100(v, (int)tam_texto(v), &u) / 100; if (u && x > 0 && x < 200) sz = x; }
        *l = sz * larg_letra(e); *a = altura_linha(e);
        return true;
    }
    if (igual(n->tag, "textarea")) {
        int cols = 20, rows = 2, u; const char *v;
        if ((v = atributo_m(n, "cols"))) { int x = num100(v, (int)tam_texto(v), &u) / 100; if (u && x > 0) cols = x; }
        if ((v = atributo_m(n, "rows"))) { int x = num100(v, (int)tam_texto(v), &u) / 100; if (u && x > 0) rows = x; }
        *l = cols * larg_letra(e); *a = rows * altura_linha(e);
        return true;
    }
    if (igual(n->tag, "select")) {
        /* a opção mais larga (inclusive dentro de optgroup) mais o espaço da seta */
        int mx = 0;
        no_m *pilha[16]; int np = 0;
        for (no_m *o = n->filho; o || np;) {
            if (!o) { o = pilha[--np]->prox; continue; }
            if (!o->texto && igual(o->tag, "optgroup") && o->filho && np < 16) { pilha[np++] = o; o = o->filho; continue; }
            if (!o->texto && igual(o->tag, "option") && o->filho && o->filho->texto) { int w = larg_texto(e, o->filho->t, o->filho->nt); if (w > mx) mx = w; }
            o = o->prox;
        }
        *l = mx + SELECT_SETA; *a = altura_linha(e);
        return true;
    }
    return false;
}

/* ------------------------------------------------- medidas intrínsecas */

/* Fonte da web do estilo: a face carregada mais parecida (peso, itálico); NULL usa o bitmap. */
/* Distância de uma faixa ao valor pedido, na ordem de preferência do CSS Fonts 4 (5.2):
 * dentro da faixa = 0; senão, para o peso: até 500 procura primeiro abaixo, acima
 * de 500 primeiro acima (400..500 é caso à parte); para a largura, até 100% primeiro
 * as mais estreitas. Quanto menor, melhor. */
static int dist_peso(int w, int a, int b)
{
    if (w >= a && w <= b) return 0;
    if (w >= 400 && w <= 500) {
        if (a > w && a <= 500) return a - w;          /* até 500, para cima */
        if (b < w) return 1000 + (w - b);             /* depois para baixo */
        return 2000 + (a - w);                        /* por fim, acima de 500 */
    }
    if (w < 400) return b < w ? w - b : 1000 + (a - w);
    return a > w ? a - w : 1000 + (w - b);
}
static int dist_largura(int l, int a, int b)
{
    if (l >= a && l <= b) return 0;
    if (l <= 1000) return b < l ? l - b : 10000 + (a - l);
    return a > l ? a - l : 10000 + (l - b);
}
/* font-variation-settings: "wght" 600, "wdth" 115 ... */
static int ler_fvs(const char *v, uint32_t *tags, int *vals, int max)
{
    int n = 0;
    while (v && *v && n < max) {
        while (*v && (*v == ' ' || *v == ',')) v++;
        if (*v != '"' && *v != '\'') break;
        char q = *v++;
        if (!v[0] || !v[1] || !v[2] || !v[3] || v[4] != q) break;
        tags[n] = (uint32_t)(uint8_t)v[0] << 24 | (uint32_t)(uint8_t)v[1] << 16 | (uint32_t)(uint8_t)v[2] << 8 | (uint8_t)v[3];
        v += 5;
        while (*v == ' ') v++;
        int u; const char *f = v;
        while (*f && *f != ',') f++;
        char b[24]; int k = (int)(f - v) < 23 ? (int)(f - v) : 23; memcpy(b, v, (size_t)k); b[k] = 0;
        int x = num100(b, k, &u);
        if (!u) break;
        vals[n++] = x;
        v = f;
    }
    return n;
}
static fonte_t *fonte_de_web(const estilo_t *e);
static fonte_t *fonte_de(const estilo_t *e)
{
    fonte_t *f = e->fam >= 0 && mo ? fonte_de_web(e) : NULL;
    return f ? f : fonte_sistema(e->generica, (e->pesonum ? e->pesonum : 400) >= 600, e->italico);
}
static fonte_t *fonte_de_web(const estilo_t *e)
{
    if (e->fam < 0 || !mo) return NULL;
    mo->fam_usada |= 1u << e->fam;
    int melhor = -1; long nota = 0x7FFFFFFF;
    int w = e->pesonum ? e->pesonum : 400, l = e->largura ? e->largura : 1000;
    /* casa pelos descritores entre todas as faces (como o navegador) e só baixa a escolhida */
    for (int i = 0; i < mo->n_faces; i++) {
        if (mo->faces[i].fam != e->fam || (mo->faces[i].tentou && !mo->faces[i].f)) continue;
        /* largura pesa mais que estilo, que pesa mais que peso (cabe em 32 bits) */
        long n = (long)dist_largura(l, mo->faces[i].l_min, mo->faces[i].l_max) * 10000L +
                 (mo->faces[i].italico == e->italico ? 0 : 5000L) + dist_peso(w, mo->faces[i].p_min, mo->faces[i].p_max);
        if (n < nota) { nota = n; melhor = i; }
    }
    if (melhor < 0) return NULL;
    fonte_t *f = mo->faces[melhor].f;
    if (!f) { mo->faces[melhor].quer = 1; return NULL; }   /* até chegar, a fonte de reserva */
    if (e->italico && !mo->faces[melhor].italico) {   /* pediu itálico e a família não tem: inclina */
        if (!mo->faces[melhor].obl) mo->faces[melhor].obl = fonte_obliqua(f);
        if (mo->faces[melhor].obl) return mo->faces[melhor].obl;
    }
    if (!fonte_variavel(f)) return f;
    /* fonte variável: instância com o peso e a largura pedidos (presos à faixa da face) e o font-variation-settings por cima */
    typeof(mo->faces[0]) *F = &mo->faces[melhor];
    int ww = w < F->p_min ? F->p_min : w > F->p_max ? F->p_max : w;
    int ll = l < F->l_min ? F->l_min : l > F->l_max ? F->l_max : l;
    unsigned h = 0;
    for (const char *p = e->fvs; p && *p; p++) h = h * 31 + (uint8_t)*p;
    for (int i = 0; i < F->n_inst; i++) if (F->inst[i].w == ww && F->inst[i].l == ll && F->inst[i].fvs == h) return F->inst[i].f;
    uint32_t tags[12]; int vals[12], n = 0;
    tags[n] = 0x77676874; vals[n++] = ww * 100;          /* wght */
    tags[n] = 0x77647468; vals[n++] = ll * 10;           /* wdth (%) */
    n += ler_fvs(e->fvs, tags + n, vals + n, 10);        /* os de depois valem mais */
    /* a ordem importa: font-variation-settings substitui wght/wdth */
    uint32_t t2[12]; int v2[12], n2 = 0;
    for (int i = 0; i < n; i++) {
        int k = 0; while (k < n2 && t2[k] != tags[i]) k++;
        t2[k] = tags[i]; v2[k] = vals[i]; if (k == n2) n2++;
    }
    /* as instâncias vivem até o fim da página: os comandos de texto apontam para elas */
    if (F->n_inst >= 24) return f;
    fonte_t *inst = fonte_instancia(f, t2, v2, n2);
    if (!inst) return f;
    int k = F->n_inst++;
    F->inst[k].w = (uint16_t)ww; F->inst[k].l = (uint16_t)ll; F->inst[k].fvs = h; F->inst[k].f = inst;
    return inst;
}
/* Maiúscula/minúscula de um código (Latin-1, Latin Extended-A, grego, cirílico). */
static uint32_t cp_maiusc(uint32_t c)
{
    if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7)) return c - 32;
    if (c == 0xFF) return 0x178;
    if (c >= 0x100 && c <= 0x17F && c != 0x130 && c != 0x131 && c != 0x138 && c != 0x149 && c != 0x17F) {
        bool par_impar = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);   /* nesses blocos a maiúscula é a ímpar */
        if (par_impar ? !(c & 1) : (c & 1)) return c - 1;
        return c;
    }
    if (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) return c - 32;
    if (c == 0x3C2) return 0x3A3;
    if (c >= 0x430 && c <= 0x44F) return c - 32;
    if (c >= 0x450 && c <= 0x45F) return c - 80;
    return c;
}
static uint32_t cp_minusc(uint32_t c)
{
    if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7)) return c + 32;
    if (c == 0x178) return 0xFF;
    if (c >= 0x100 && c <= 0x17F && c != 0x130 && c != 0x131 && c != 0x138 && c != 0x149 && c != 0x17F) {
        bool par_impar = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
        if (par_impar ? (c & 1) : !(c & 1)) return c + 1;
        return c;
    }
    if (c >= 0x391 && c <= 0x3A9 && c != 0x3A2) return c + 32;
    if (c >= 0x410 && c <= 0x42F) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    return c;
}
/* Próximo caractere do texto (UTF-8) já com text-transform; devolve os bytes usados. */
static int prox_car(const estilo_t *e, const char *t, int i, int n, uint32_t *cp)
{
    int k = utf8_ler(t + i, n - i, cp);
    if (e->maiusc == 1 || (e->maiusc == 3 && (i == 0 || t[i - 1] == ' '))) *cp = cp_maiusc(*cp);
    else if (e->maiusc == 2) *cp = cp_minusc(*cp);
    return k;
}
/* Largura de um texto: avanços da fonte da web, ou letra fixa do bitmap por caractere. */
static int larg_texto(const estilo_t *e, const char *t, int n)
{
    fonte_t *f = fonte_de(e);
    int s = 0;
    for (int i = 0; i < n;) {
        uint32_t cp;
        i += prox_car(e, t, i, n, &cp);
        s += (f ? fonte_avanco(f, cp, e->tam) : 64 * larg_letra(e)) + e->ls64;
    }
    return (s + 32) / 64;
}
static int larg_car(const estilo_t *e, char ch) { return larg_texto(e, &ch, 1); }

/* maior trecho inquebrável de uma palavra (oportunidades da UAX #14) */
static int maior_trecho(const estilo_t *e, const char *t, int nt)
{
    int n = 0;
    for (int p = 0; p < nt;) { uint32_t cp; p += utf8_ler(t + p, nt - p, &cp); n++; }
    if (n < 2 || e->branco == 2) return larg_texto(e, t, nt);
    uint32_t *cps = aloca((unsigned)n * 4 + 4); uint8_t *r = aloca((unsigned)n + 2); int *by = aloca((unsigned)(n + 1) * sizeof(int));
    if (!cps || !r || !by) { if (cps) libera(cps); if (r) libera(r); if (by) libera(by); return larg_texto(e, t, nt); }
    int q = 0;
    for (int p = 0; p < nt;) { by[q] = p; p += utf8_ler(t + p, nt - p, &cps[q]); q++; }
    by[n] = nt;
    quebra_linha(cps, n, r);
    int maior = 0, ini = 0;
    for (int j = 1; j <= n; j++) {
        if (j < n && r[j] == 0) continue;
        int w = larg_texto(e, t + by[ini], by[j] - by[ini]);
        if (w > maior) maior = w;
        ini = j;
    }
    libera(cps); libera(r); libera(by);
    return maior;
}

static void medir_inline(no_m *n, int *mx, int *mn, int *linha)
{
    /* percorre filhos inline acumulando a linha corrente (max) e o maior trecho inquebrável (min) */
    for (no_m *c = n->filho; c; c = c->prox) {
        if (c->texto) {
            if (c->texto == 2 || c->txt_oculto) continue;
            const estilo_t *e = &c->pai->e;
            for (int i = 0; i < c->nt;) {
                char ch = c->t[i];
                if (e->branco == 1 && ch == '\n') { if (*linha > *mx) *mx = *linha; *linha = 0; i++; continue; }
                if (eh_esp(ch) && e->branco != 1) { *linha += larg_car(e, ' '); i++; continue; }
                int k = i;
                /* em pre o espaço é parte do trecho: só o \n quebra (senão k não anda) */
                while (k < c->nt && (e->branco == 1 ? c->t[k] != '\n' : !eh_esp(c->t[k]))) k++;
                int w = larg_texto(e, c->t + i, k - i), m = e->branco == 1 ? w : maior_trecho(e, c->t + i, k - i);
                if (m > *mn) *mn = m;
                *linha += w;
                i = k;
            }
            continue;
        }
        estilo_t *e = &c->e;
        if (e->display == D_NONE || fora_do_fluxo(c)) continue;
        if (igual(c->tag, "br")) { if (*linha > *mx) *mx = *linha; *linha = 0; continue; }
        if (eh_bloco(e->display) && !e->flutua) {
            if (*linha > *mx) *mx = *linha;
            *linha = 0;
            int a = medir_max(c), b = medir_min(c);
            if (a > *mx) *mx = a;
            if (b > *mn) *mn = b;
            continue;
        }
        if (e->flutua || eh_atomico(c)) {
            int a = medir_max(c), b = medir_min(c);
            *linha += a;
            if (b > *mn) *mn = b;
            continue;
        }
        caixa_modelo(c, 0);
        *linha += c->ml + c->mr + extra_h(c);
        medir_inline(c, mx, mn, linha);
    }
}

static void medir(no_m *n)
{
    if (n->max_c >= 0) return;
    estilo_t *e = &n->e;
    caixa_modelo(n, 0);
    int ex = extra_h(n) + n->ml + n->mr;
    int w = res_med(&e->larg, -1, e);
    if (w >= 0) {
        if (!e->caixa_borda) w += extra_h(n); else if (w < extra_h(n)) w = extra_h(n);
        n->max_c = n->min_c = w + n->ml + n->mr;
        return;
    }
    int l, a;
    if (tamanho_natural(n, &l, &a)) {
        int h = res_med(&e->alt, -1, e);
        if (h >= 0 && a > 0 && igual(n->tag, "img")) l = l * h / a;
        n->max_c = n->min_c = l + ex;
        return;
    }
    int mx = 0, mn = 0, linha = 0;
    if (e->display == D_FLEX || e->display == D_IFLEX) {
        int vao = res_med(&e->vao_c, 0, e); if (vao < 0) vao = 0;
        int k = 0;
        for (no_m *c = n->filho; c; c = c->prox) {
            if (c->texto || c->e.display == D_NONE || fora_do_fluxo(c)) continue;
            int a2 = medir_max(c), b2 = medir_min(c);
            if (e->dir & 1) { if (a2 > mx) mx = a2; }
            else mx += a2 + (k ? vao : 0);
            /* CSS Flexbox 9.9.1: numa linha só (row, nowrap) o min-content é a soma
             * das contribuições dos itens mais os gaps; com quebra ou em coluna, a maior */
            if (!(e->dir & 1) && !e->quebra) mn += b2 + (k ? vao : 0);
            else if (b2 > mn) mn = b2;
            k++;
        }
    } else if (e->display == D_GRID) {
        int k = 0, maior = 0, vao = res_med(&e->vao_c, 0, e); if (vao < 0) vao = 0;
        for (no_m *c = n->filho; c; c = c->prox) {
            if (c->texto || c->e.display == D_NONE || fora_do_fluxo(c)) continue;
            int a2 = medir_max(c), b2 = medir_min(c);
            if (a2 > maior) maior = a2;
            if (b2 > mn) mn = b2;
            k++;
        }
        int cols = e->n_col && !e->col_rep_auto ? e->n_col : 1;
        if (cols > k && k) cols = k;
        int fixo = 0;
        for (int i = 0; i < e->n_col && !e->col_rep_auto; i++) if (e->col[i].u == U_PX) fixo += e->col[i].v;
        mx = fixo > maior * cols ? fixo : maior * cols + vao * (cols - 1);
    } else if (e->display == D_TABLE || e->display == D_ROWGROUP || e->display == D_ROW) {
        /* soma das células por linha */
        for (no_m *c = n->filho; c; c = c->prox) {
            if (c->texto || c->e.display == D_NONE) continue;
            if (c->e.display == D_CELL) { mx += medir_max(c); if (medir_min(c) > mn) mn = medir_min(c); }
            else { int a2 = medir_max(c), b2 = medir_min(c); if (a2 > mx) mx = a2; if (b2 > mn) mn = b2; }
        }
        if (e->display == D_ROW) { int s = 0; for (no_m *c = n->filho; c; c = c->prox) if (!c->texto && c->e.display == D_CELL) s += medir_min(c); if (s > mn) mn = s; }
    } else {
        medir_inline(n, &mx, &mn, &linha);
        if (linha > mx) mx = linha;
    }
    int mw = res_med(&e->max_l, -1, e);
    if (mw >= 0 && mx > mw) mx = mw;
    if (mn > mx) mn = mx;
    n->max_c = mx + ex;
    n->min_c = mn + ex;
}
static int medir_max(no_m *n) { medir(n); return n->max_c; }
static int medir_min(no_m *n) { medir(n); return n->min_c; }

/* ------------------------------------------------------ inline e linhas */

typedef struct {
    no_m *no;           /* texto: nó de texto; átomo: o elemento */
    const estilo_t *e;
    const char *t; int nt;
    int l, a;
    uint8_t tipo;       /* 0 palavra, 1 espaço, 2 átomo, 3 quebra */
    int alvo;
} item_t;

static item_t *itens; static int n_itens, cap_itens;

static void por_item(item_t *it)
{
    if (n_itens == cap_itens) {
        int nc = cap_itens ? cap_itens * 2 : 1024;
        item_t *q = m_novo(mo, nc * (int)sizeof(item_t));
        if (!q) return;
        if (n_itens) memcpy(q, itens, (size_t)n_itens * sizeof(item_t));
        itens = q; cap_itens = nc;
    }
    itens[n_itens++] = *it;
}

static int alvo_link(no_m *n);

static void coletar(no_m *n, int alvo, contexto_t *ctx, no_m *bloco_dono, int cw, int *y_flut);
static void coletar_no(no_m *c, no_m *n, int alvo, contexto_t *ctx, no_m *bloco_dono, int cw, int *y_flut);

/* Coloca um float no contexto, na altura y (relativa ao bloco). */
static void colocar_float(no_m *f, no_m *bloco, contexto_t *ctx, int cw, int y)
{
    estilo_t *e = &f->e;
    caixa_modelo(f, cw);
    int w = res_med(&e->larg, cw, e);
    if (w < 0) { int mx = medir_max(f) - f->ml - f->mr, mn = medir_min(f) - f->ml - f->mr; w = mx < cw ? mx : (mn > cw ? mn : cw); w -= extra_h(f); if (w < 0) w = 0; }
    else if (e->caixa_borda) w -= extra_h(f);
    layout_no(f, cw, w + extra_h(f), -1);
    int ow = f->l + f->ml + f->mr, oh = f->a + f->mt + f->mb;
    int x0 = bloco->bl[3] + bloco->pl[3], x1 = x0 + cw;
    /* desce até caber */
    for (int volta = 0; volta < 64; volta++) {
        int l = x0, r = x1, prox_y = INF;
        for (int i = 0; i < ctx->n; i++) {
            flut_t *q = &ctx->f[i];
            if (q->y1 <= y || q->y0 >= y + oh) continue;
            if (q->lado == 1 && q->x1 > l) l = q->x1;
            if (q->lado == 2 && q->x0 < r) r = q->x0;
            if (q->y1 < prox_y) prox_y = q->y1;
        }
        if (r - l >= ow || prox_y == INF) {
            f->x = (e->flutua == 1 ? l : r - ow) + f->ml;
            f->y = y + f->mt;
            if (ctx->n < 64) { flut_t *q = &ctx->f[ctx->n++]; q->y0 = y; q->y1 = y + oh; q->x0 = f->x - f->ml; q->x1 = f->x - f->ml + ow; q->lado = e->flutua; }
            return;
        }
        y = prox_y;
    }
    f->x = x0 + f->ml; f->y = y + f->mt;
}

/* Uma "palavra" (sem espaços): as oportunidades de quebra da UAX #14 dentro
 * dela (CJK, depois de hífen, barras etc.) viram itens de largura zero. */
static int cw_coleta = INF;    /* a largura disponível do bloco que se está a coletar */
static void palavra_quebravel(no_m *c, const estilo_t *e, int i, int k, int alvo, bool ascii)
{
    int n = 0;
    for (int p = i; p < k;) { uint32_t cp; p += utf8_ler(c->t + p, k - p, &cp); n++; }
    /* D271: word-break: break-all parte em qualquer letra; overflow-wrap: anywhere/break-word, só a palavra que não cabe */
    if (e->parte && n > 1 && n <= 4000 && e->branco != 2 && e->branco != 1 && cw_coleta >= 3 * e->tam && ((e->parte & 2) || larg_texto(e, c->t + i, k - i) > cw_coleta)) {
        for (int p = i; p < k;) {
            uint32_t cp; int nb = utf8_ler(c->t + p, k - p, &cp);
            item_t it = { c, e, c->t + p, nb, larg_texto(e, c->t + p, nb), altura_linha(e), 0, alvo };
            por_item(&it);
            p += nb;
            if (p < k) { item_t op = { c, e, NULL, 0, 0, altura_linha(e), 8, alvo }; por_item(&op); }
        }
        return;
    }
    uint32_t *cps = n > 1 && e->branco != 2 ? aloca((unsigned)n * 4 + 4) : NULL;
    uint8_t *r = cps ? aloca((unsigned)n + 2) : NULL;
    if (!r) {
        if (cps) libera(cps);
        item_t it = { c, e, c->t + i, k - i, larg_texto(e, c->t + i, k - i), altura_linha(e), 0, alvo };
        por_item(&it);
        return;
    }
    int *bytes = aloca((unsigned)(n + 1) * sizeof(int));
    int q = 0;
    for (int p = i; p < k;) { if (bytes) bytes[q] = p; p += utf8_ler(c->t + p, k - p, &cps[q]); q++; }
    if (bytes) bytes[n] = k;
    quebra_linha(cps, n, r);
    (void)ascii;
    int ini = 0;
    for (int j = 1; j <= n; j++) {
        if (j < n && r[j] == 0) continue;
        int b0 = bytes ? bytes[ini] : i, b1 = bytes ? bytes[j] : k;
        item_t it = { c, e, c->t + b0, b1 - b0, larg_texto(e, c->t + b0, b1 - b0), altura_linha(e), 0, alvo };
        por_item(&it);
        if (j < n) { item_t op = { c, e, NULL, 0, 0, altura_linha(e), 8, alvo }; por_item(&op); }   /* oportunidade */
        ini = j;
    }
    if (bytes) libera(bytes);
    libera(r); libera(cps);
}

static void coletar_no(no_m *c, no_m *n, int alvo, contexto_t *ctx, no_m *bloco_dono, int cw, int *y_flut)
{
    do {
        if (c->texto) {
            if (c->texto == 2 || !c->nt || c->txt_oculto) return;
            const estilo_t *e = &n->e;
            cw_coleta = cw;
            if (e->visivel) { item_t it = { c, e, NULL, 0, larg_texto(e, c->t, c->nt), altura_linha(e), 1, -1 }; it.l = 0; (void)it; }
            int i = 0;
            while (i < c->nt) {
                char ch = c->t[i];
                if (e->branco == 1) {
                    if (ch == '\n') { item_t it = { c, e, NULL, 0, 0, altura_linha(e), 3, alvo }; por_item(&it); i++; continue; }
                    int k = i;
                    while (k < c->nt && c->t[k] != '\n') k++;
                    item_t it = { c, e, c->t + i, k - i, larg_texto(e, c->t + i, k - i), altura_linha(e), 0, alvo };
                    por_item(&it);
                    i = k;
                    continue;
                }
                if (eh_esp(ch)) {
                    while (i < c->nt && eh_esp(c->t[i])) i++;
                    item_t it = { c, e, " ", 1, larg_car(e, ' ') + e->esp_pal, altura_linha(e), 1, alvo };
                    if (it.l < 0) it.l = 0;
                    if (e->branco == 2) it.tipo = 0;
                    por_item(&it);
                    continue;
                }
                int k = i;
                bool ascii = true;
                while (k < c->nt && !eh_esp(c->t[k])) { if ((uint8_t)c->t[k] >= 0x80) ascii = false; k++; }
                palavra_quebravel(c, e, i, k, alvo, ascii);
                i = k;
            }
            return;
        }
        estilo_t *e = &c->e;
        if (e->display == D_NONE) return;
        c->x = c->y = 0;
        if (fora_do_fluxo(c)) { c->l = c->a = 0; item_t it = { c, e, NULL, 0, 0, 0, 4, alvo }; por_item(&it); return; }
        int al = alvo_link(c);
        if (al < 0) al = alvo;
        if (e->flutua) {
            item_t it = { c, e, NULL, 0, 0, 0, 5, al }; por_item(&it);
            return;
        }
        if (igual(c->tag, "br")) { item_t it = { c, &n->e, NULL, 0, 0, altura_linha(&n->e), 3, al }; por_item(&it); return; }
        if (eh_atomico(c) || eh_bloco(e->display)) {
            item_t it = { c, e, NULL, 0, 0, 0, 2, al };
            por_item(&it);
            return;
        }
        /* inline comum: margem/padding horizontais viram espaço */
        caixa_modelo(c, cw);
        int esq = c->ml + c->bl[3] + c->pl[3], dir = c->mr + c->bl[1] + c->pl[1];
        if (esq > 0) { item_t it = { c, e, NULL, 1, esq, 0, 6, al }; por_item(&it); }     /* nt: 1 = a ponta esquerda, 2 = a direita */
        c->alvo = al;
        coletar(c, al, ctx, bloco_dono, cw, y_flut);
        if (dir > 0) { item_t it = { c, e, NULL, 2, dir, 0, 6, al }; por_item(&it); }
        } while (0);
}

static void coletar(no_m *n, int alvo, contexto_t *ctx, no_m *bloco_dono, int cw, int *y_flut)
{
    for (no_m *c = n->filho; c; c = c->prox) coletar_no(c, n, alvo, ctx, bloco_dono, cw, y_flut);
    (void)y_flut;
}

static void bordas_flut(contexto_t *ctx, int y, int h, int x0, int x1, int *l, int *r)
{
    *l = x0; *r = x1;
    for (int i = 0; i < ctx->n; i++) {
        flut_t *q = &ctx->f[i];
        if (q->y1 <= y || q->y0 >= y + h) continue;
        if (q->lado == 1 && q->x1 > *l) *l = q->x1;
        if (q->lado == 2 && q->x0 < *r) *r = q->x0;
    }
}

/* D681: los fragmentos de línea eran el mayor gasto de cada maquetación (unos 800 KB en una portada de
 * periódico) y se quedaban en la arena hasta cerrar la página. Ahora salen de bloques propios del motor
 * que se reusan: cada maquetación borra los frags de todos los nodos (dom_limpar_layout) y vuelve a
 * empezar por el primer bloque (frag_atual = NULL). Los bloques se recorren siempre en el mismo orden,
 * así que un frag viejo que quedara colgado de un nodo suelto solo apunta a frags posteriores: la
 * cadena acaba. */
static frag_t *novo_frag(void)
{
    enum { FRAGS_BLOCO = 1024 };
    motor_t *m = mo;
    int sz = (int)sizeof(frag_t);
    bloco_m *b = m->frag_atual;
    if (!b || b->usado + sz > b->cap) {
        bloco_m *prox = b ? b->prox : m->frag_blocos;
        if (!prox) {
            prox = aloca(sizeof(bloco_m) + (size_t)FRAGS_BLOCO * sizeof(frag_t));
            if (!prox) return NULL;
            prox->prox = NULL; prox->cap = FRAGS_BLOCO * sz;
            if (b) b->prox = prox; else m->frag_blocos = prox;
        }
        prox->usado = 0;
        m->frag_atual = b = prox;
    }
    frag_t *f = (frag_t *)(void *)((char *)(b + 1) + b->usado);
    b->usado += sz;
    memset(f, 0, sizeof *f);
    return f;
}

/* Monta as linhas dos itens [i0, i1) no bloco; y relativo ao bloco. Devolve o novo y. */
static int montar_linhas(no_m *bloco, int i0, int i1, int y, int cw, contexto_t *ctx, int *larg_usada)
{
    estilo_t *be = &bloco->e;
    int x0 = bloco->bl[3] + bloco->pl[3];
    /* atômicos: layout antes, para saber o tamanho */
    for (int i = i0; i < i1; i++) {
        item_t *it = &itens[i];
        if (it->tipo != 2) continue;
        no_m *c = it->no;
        estilo_t *e = &c->e;
        caixa_modelo(c, cw);
        int w = res_med(&e->larg, cw, e);
        int nl, na;
        bool nat = tamanho_natural(c, &nl, &na);
        int h = res_med(&e->alt, -1, e);
        if (w >= 0) { if (!e->caixa_borda) w += extra_h(c); }
        else if (nat) {
            if (igual(c->tag, "img") && h >= 0 && na > 0) w = nl * (e->caixa_borda ? h - extra_v(c) : h) / na + extra_h(c);
            else w = nl + extra_h(c);
        } else if (eh_bloco(e->display) && !(e->display == D_TABLE)) w = cw - c->ml - c->mr;
        else {
            int mx = medir_max(c) - c->ml - c->mr, mn = medir_min(c) - c->ml - c->mr;
            int disp = cw - c->ml - c->mr;
            w = mx < disp ? mx : (mn > disp ? mn : disp);
        }
        int mw = res_med(&e->max_l, cw, e);
        if (mw >= 0 && w > mw + (e->caixa_borda ? 0 : extra_h(c))) w = mw + (e->caixa_borda ? 0 : extra_h(c));
        if (nat && h < 0 && igual(c->tag, "img") && nl > 0) { int ww = w - extra_h(c); na = na * ww / nl; }
        layout_no(c, cw, w, nat && h < 0 ? na + extra_v(c) : -1);
        it = &itens[i];   /* o layout aninhado pode ter realocado a lista */
        it->l = c->l + c->ml + c->mr;
        it->a = c->a + c->mt + c->mb;
        if (eh_bloco(e->display)) it->tipo = 7;   /* bloco no meio do inline (dentro de <a> ou <span>) */
    }
    int i = i0;
    int max_w = 0;
    bool primeira = true;
    while (i < i1) {
        /* pula espaços no início da linha */
        while (i < i1 && itens[i].tipo == 1) i++;
        if (i >= i1) break;
        if (itens[i].tipo == 7) {   /* bloco interno: linha própria */
            item_t *it = &itens[i];
            no_m *c = it->no;
            int l, r;
            bordas_flut(ctx, y, it->a, x0, x0 + cw, &l, &r);
            c->x = l + c->ml; c->y = y + c->mt;
            no_m *p = c->pai;
            while (p && p != bloco) { c->x -= p->x; c->y -= p->y; p = p->pai; }
            y += it->a;
            if (it->l > max_w) max_w = it->l;
            i++;
            continue;
        }
        int lh = 0;
        int l, r;
        int h_prev = altura_linha(be);
        bordas_flut(ctx, y, h_prev, x0, x0 + cw, &l, &r);
        if (primeira && be->recuo.v) {      /* text-indent: só a primeira linha do bloco (D271) */
            int ind = res_med(&be->recuo, cw, be);
            if (ind > 0 && ind < r - l) l += ind;
        }
        int disp = r - l;
        /* junta itens até encher */
        int j = i, w = 0, ult_quebra = -1, w_quebra = 0;
        bool nowrap = be->branco == 2;
        while (j < i1) {
            item_t *it = &itens[j];
            if (it->tipo == 3) break;
            if (it->tipo == 7) break;
            if (it->tipo == 4 || it->tipo == 5) { j++; continue; }
            if (it->tipo == 1 || it->tipo == 8) { ult_quebra = j; w_quebra = w; }
            if (it->tipo == 8) { j++; continue; }
            if (w + it->l > disp && j > i && !nowrap && it->tipo != 1) {
                if (ult_quebra > i) { j = ult_quebra; w = w_quebra; }
                else if (ctx->n && disp < cw && w == 0) { /* desce abaixo do float */ }
                break;
            }
            w += it->l;
            j++;
            if (it->tipo == 2 && it->no->e.display != D_INLINE && j < i1 && itens[j].tipo == 2) { ult_quebra = j; w_quebra = w; }
        }
        if (j == i && i < i1 && itens[i].tipo != 3 && itens[i].tipo != 7) {
            if (ctx->n && disp < cw) {   /* não coube ao lado do float: desce */
                int prox = INF;
                for (int q = 0; q < ctx->n; q++) if (ctx->f[q].y1 > y && ctx->f[q].y1 < prox) prox = ctx->f[q].y1;
                if (prox < INF) { y = prox; continue; }
            }
            w = itens[i].l; j = i + 1;
        }
        /* tira espaços do fim */
        int fim = j;
        while (fim > i && itens[fim - 1].tipo == 1) { w -= itens[fim - 1].l; fim--; }
        /* altura da linha */
        int sobe = 0, desce = 0;   /* em relação à linha de base */
        for (int q = i; q < fim; q++) {
            item_t *it = &itens[q];
            if (it->tipo == 0 || it->tipo == 1 || it->tipo == 6) {
                int a = altura_linha(it->e), t = it->e->tam;
                int s = (a - t) / 2 + t * 4 / 5, d = a - s;
                if (s > sobe) sobe = s;
                if (d > desce) desce = d;
            } else if (it->tipo == 2) {
                uint8_t va = it->no->e.vert;
                if (va == 1) { int s = it->a / 2 + be->tam / 4, d = it->a - s; if (s > sobe) sobe = s; if (d > desce) desce = d; }
                else if (it->a > sobe) sobe = it->a;
            }
        }
        if (fim == i) { int a = altura_linha(be); sobe = a * 4 / 5; desce = a - sobe; }
        lh = sobe + desce;
        if (primeira && lh == 0) lh = 0;
        /* posição horizontal */
        int x = l;
        if (be->alinha == 1) x += (disp - w) / 2;
        else if (be->alinha == 2) x += disp - w;
        if (x < l && be->alinha) x = l;
        int base = y + sobe;
        /* D271: o fundo e a borda dos elementos em linha (<span>, <a>, <mark>, <code>...):
         * uma caixa por linha, do primeiro ao último item do elemento nela; vai antes do texto. */
        {
            struct { no_m *no; int x0, x1; uint8_t pontas; } dec[12]; int nd = 0;
            int xq = x;
            for (int q = i; q < fim; q++) {
                item_t *it = &itens[q];
                if (it->tipo != 0 && it->tipo != 1 && it->tipo != 2 && it->tipo != 6) continue;
                no_m *p = it->tipo == 6 ? it->no : it->no->pai;
                for (int prof = 0; p && p != bloco && prof < 16; p = p->pai, prof++) {
                    const estilo_t *pe2 = &p->e;
                    if (pe2->display != D_INLINE) break;
                    if (!(pe2->fundo || pe2->grad || pe2->bg_url || p->bl[0] || p->bl[1] || p->bl[2] || p->bl[3])) continue;
                    int k = 0;
                    while (k < nd && dec[k].no != p) k++;
                    if (k == nd) { if (nd == 12) continue; dec[nd].no = p; dec[nd].x0 = xq; dec[nd].x1 = xq + it->l; dec[nd].pontas = 0; nd++; }
                    if (xq < dec[k].x0) dec[k].x0 = xq;
                    if (xq + it->l > dec[k].x1) dec[k].x1 = xq + it->l;
                    if (it->tipo == 6 && it->no == p) dec[k].pontas |= (uint8_t)it->nt;
                }
                xq += it->l;
            }
            for (int k = nd - 1; k >= 0; k--) {      /* os de fora primeiro */
                no_m *p = dec[k].no;
                frag_t *f = novo_frag();
                if (!f) return y;
                int t = p->e.tam;
                if (dec[k].pontas & 1) dec[k].x0 += p->ml;
                if (dec[k].pontas & 2) dec[k].x1 -= p->mr;
                f->dono = bloco; f->estilo_de = p;
                f->x = dec[k].x0; f->l = dec[k].x1 - dec[k].x0;
                f->y = base - t * 17 / 20 - p->pl[0] - p->bl[0]; f->a = t * 23 / 20 + p->pl[0] + p->pl[2] + p->bl[0] + p->bl[2];
                f->t = NULL; f->nt = -1 - dec[k].pontas; f->alvo = -1;
                if (f->l > 0) por_frag(bloco, f);
            }
        }
        for (int q = i; q < fim; q++) {
            item_t *it = &itens[q];
            if (it->tipo == 0 || it->tipo == 1) {
                if (it->tipo == 0 && !it->e->visivel) {
                    frag_t *f = novo_frag();
                    if (!f) return y;
                    int t = it->e->tam;
                    f->dono = bloco; f->estilo_de = it->no;
                    f->x = x; f->y = base - t * 4 / 5; f->l = it->l; f->a = t;
                    f->t = it->t; f->nt = it->nt; f->alvo = it->alvo;
                    por_frag(bloco, f);
                } else if (it->tipo == 1 && it->alvo >= 0 && it->e->sublinha) {
                    frag_t *f = novo_frag();
                    if (!f) return y;
                    int t = it->e->tam;
                    f->dono = bloco; f->estilo_de = it->no;
                    f->x = x; f->y = base - t * 4 / 5; f->l = it->l; f->a = t;
                    f->t = " "; f->nt = 1; f->alvo = it->alvo;
                    por_frag(bloco, f);
                }
                x += it->l;
            } else if (it->tipo == 6) x += it->l;
            else if (it->tipo == 2) {
                no_m *c = it->no;
                int ay = it->no->e.vert == 1 ? base - (it->a / 2 + be->tam / 4) : it->no->e.vert == 2 ? y : base - it->a;
                c->x = x + c->ml; c->y = ay + c->mt;
                no_m *p = c->pai;
                while (p && p != bloco) { c->x -= p->x; c->y -= p->y; p = p->pai; }
                if (it->alvo >= 0) c->alvo = it->alvo;
                x += it->l;
            }
        }
        if (x - l > max_w) max_w = x - l;
        /* floats e posicionados que estavam nesta linha */
        for (int q = i; q < j; q++) {
            item_t *it = &itens[q];
            if (it->tipo == 5) {
                no_m *fn = it->no;
                colocar_float(fn, bloco, ctx, cw, y);
                no_m *p = fn->pai;
                while (p && p != bloco) { fn->x -= p->x; fn->y -= p->y; p = p->pai; }
            } else if (it->tipo == 4) {
                it->no->x = x; it->no->y = y;
                no_m *p = it->no->pai;
                while (p && p != bloco) { it->no->x -= p->x; it->no->y -= p->y; p = p->pai; }
            }
        }
        y += lh;
        i = j;
        if (i < i1 && itens[i].tipo == 3) {
            if (fim == j && j > 0 && (j == i0 || itens[j - 1].tipo == 3)) y += itens[i].a;   /* <br> numa linha vazia */
            i++;
        }
        primeira = false;
    }
    /* floats e posicionados soltos depois da última linha */
    for (int q = i0; q < i1; q++) {
        item_t *it = &itens[q];
        if (it->tipo == 5 && it->no->l == 0 && it->no->a == 0 && it->no->y == 0) {
            no_m *fn = it->no;
            colocar_float(fn, bloco, ctx, cw, y);
            no_m *p = fn->pai;
            while (p && p != bloco) { fn->x -= p->x; fn->y -= p->y; p = p->pai; }
        }
    }
    if (larg_usada && max_w > *larg_usada) *larg_usada = max_w;
    return y;
}

static int alvo_link(no_m *n)
{
    /* iframe pintado (js_quadros.h): o clique vai para dentro dele */
    if (igual(n->tag, "iframe")) {
        const char *q = atributo_m(n, "data-sagui-quadro");
        if (!q) return -1;
        if (n->alvo >= 0) return n->alvo;
        if (!crescer_v(mo, (void **)&mo->alvos, &mo->cap_alvos, mo->n_alvos + 1, sizeof(motor_alvo_t))) return -1;
        motor_alvo_t *a = &mo->alvos[mo->n_alvos];
        memset(a, 0, sizeof *a);
        a->tipo = MA_QUADRO; a->js = texto_para_int(q); a->campo = -1; a->href = ""; a->dom = -1;
        n->alvo = mo->n_alvos;
        return mo->n_alvos++;
    }
    /* (alvos de link não têm campo) */
    const char *js = atributo_m(n, "data-sagui-js");
    if (js && !igual(n->tag, "a") && !igual(n->tag, "button") && !igual(n->tag, "input") && !igual(n->tag, "textarea") && !igual(n->tag, "select")) {
        /* elemento com clique do JavaScript: o elemento inteiro é o alvo */
        if (n->alvo >= 0) return n->alvo;
        if (!crescer_v(mo, (void **)&mo->alvos, &mo->cap_alvos, mo->n_alvos + 1, sizeof(motor_alvo_t))) return -1;
        motor_alvo_t *a = &mo->alvos[mo->n_alvos];
        memset(a, 0, sizeof *a);
        a->tipo = MA_LINK;
        char u[32];
        formatar_texto(u, sizeof u, "sagui-js:%s", js);
        a->href = m_dup(mo, u, (int)tam_texto(u));
        a->js = texto_para_int(js);
        a->campo = -1;
        a->dom = n->dom;
        n->alvo = mo->n_alvos;
        return mo->n_alvos++;
    }
    if (igual(n->tag, "a")) {
        const char *h = atributo_m(n, "href");
        if (h && h[0] && !(h[0] == '#' && !h[1])) {
            if (n->alvo >= 0) return n->alvo;
            if (!crescer_v(mo, (void **)&mo->alvos, &mo->cap_alvos, mo->n_alvos + 1, sizeof(motor_alvo_t))) return -1;
            motor_alvo_t *a = &mo->alvos[mo->n_alvos];
            memset(a, 0, sizeof *a);
            a->tipo = MA_LINK;
            a->js = -1; a->campo = -1;
            /* o elemento do DOM: o clique chama o tratador, se o houver (D160) */
            a->dom = n->dom;
            char u[600];
            juntar(mo->url, h, u, sizeof u);
            a->href = m_dup(mo, u, (int)tam_texto(u));
            n->alvo = mo->n_alvos;
            return mo->n_alvos++;
        }
    }
    /* elemento com um tratador de clique do JavaScript (D160): o elemento
     * inteiro é o alvo do rato, mesmo sem endereço (a navegação é a que o
     * próprio script decidir). */
    if (n->js_clique) {
        if (n->alvo >= 0) return n->alvo;
        if (!crescer_v(mo, (void **)&mo->alvos, &mo->cap_alvos, mo->n_alvos + 1, sizeof(motor_alvo_t))) return -1;
        motor_alvo_t *a = &mo->alvos[mo->n_alvos];
        memset(a, 0, sizeof *a);
        a->tipo = MA_LINK;
        a->js = -1; a->campo = -1;
        a->href = "";
        a->dom = n->dom;
        n->alvo = mo->n_alvos;
        return mo->n_alvos++;
    }
    return -1;
}

/* ------------------------------------------------------------ bloco */

static int fechar_inline(no_m *n, int ini, int y, int cw, contexto_t *ctx, int *usado)
{
    if (n_itens > ini) y = montar_linhas(n, ini, n_itens, y, cw, ctx, usado);
    n_itens = ini;
    return y;
}


/* Floats valem no contexto de formatação inteiro: um bloco filho comum
 * herda os floats do pai (transladados) e devolve os que criar. */
static contexto_t *ctx_herdado; static int her_dx, her_dy;

static bool novo_contexto(no_m *c)
{
    estilo_t *e = &c->e;
    return e->corta || e->flutua || fora_do_fluxo(c) || e->display == D_FLEX || e->display == D_IFLEX || e->display == D_GRID ||
           e->display == D_TABLE || e->display == D_IBLOCK || e->display == D_CELL;
}

/* Layout de fluxo (bloco com filhos bloco e inline). y começa no topo do conteúdo. */
static int fluxo(no_m *n, int cw, int *usado)
{
    contexto_t *ctx;
    if (mo->ctx_livres) {
        ctx = (contexto_t *)mo->ctx_livres;
        mo->ctx_livres = mo->ctx_livres->prox;
        memset(ctx, 0, sizeof *ctx);
    } else ctx = m_novo(mo, sizeof(contexto_t));
    if (!ctx) return 0;
    contexto_t *pai_ctx = ctx_herdado;
    int pdx = her_dx, pdy = her_dy, herdados = 0;
    ctx_herdado = NULL;
    if (pai_ctx) {
        for (int i = 0; i < pai_ctx->n && ctx->n < 64; i++) {
            flut_t q = pai_ctx->f[i];
            q.x0 -= pdx; q.x1 -= pdx; q.y0 -= pdy; q.y1 -= pdy;
            if (q.y1 <= 0) continue;
            ctx->f[ctx->n++] = q;
        }
        herdados = ctx->n;
    }
    int x0 = n->bl[3] + n->pl[3];
    int y = n->bl[0] + n->pl[0];
    int ini = n_itens;
    int marg_ant = 0;   /* margem de baixo do bloco anterior, para colapsar */
    bool primeiro = true;
    /* filhos efetivos: display:contents é achatado */
    no_m *pilha[16]; int np = 0;
    no_m *c = n->filho;
    while (c || np) {
        if (!c) { c = pilha[--np]->prox; continue; }
        if (!c->texto && c->e.display == D_CONTENTS && np < 16) { pilha[np++] = c; c->x = c->y = 0; c->l = c->a = 0; c = c->filho; continue; }
        bool blk = !c->texto && c->e.display != D_NONE && eh_bloco(c->e.display) && !c->e.flutua && !fora_do_fluxo(c) && c->e.display != D_IBLOCK;
        if (!blk) {
            /* inline: guarda para montar as linhas */
            if (c->texto || c->e.display != D_NONE) coletar_no(c, c->pai, -1, ctx, n, cw, NULL);
            c = c->prox;
            continue;
        }
        int y_antes = y;
        y = fechar_inline(n, ini, y, cw, ctx, usado);
        if (y != y_antes) marg_ant = 0;
        estilo_t *e = &c->e;
        if (e->limpa) {
            int maxy = y;
            for (int i = 0; i < ctx->n; i++) if ((e->limpa & ctx->f[i].lado) && ctx->f[i].y1 > maxy) maxy = ctx->f[i].y1;
            if (maxy > y) { y = maxy; marg_ant = 0; }
        }
        caixa_modelo(c, cw);
        int mt = c->mt;
        /* primeiro filho sem nada antes: a margem dele vaza para o pai (se o pai não tiver borda/padding em cima) */
        bool vaza = primeiro && y == n->bl[0] + n->pl[0] && !n->bl[0] && !n->pl[0] && !novo_contexto(n) && n->pai && n->pai->pai &&
                    n->e.display == D_BLOCK && mt > 0;
        int col = primeiro && (n->bl[0] + n->pl[0]) == 0 && n->pai && n->e.display != D_FLEX ? 0 : 1;
        (void)col;
        int dy = mt > marg_ant ? mt - marg_ant : 0;
        if (mt < 0) dy = mt;
        if (vaza) { n->colapso = mt; dy = 0; }
        int bw = cw - c->ml - c->mr;
        int w = -1;
        if (!novo_contexto(c)) { ctx_herdado = ctx; her_dx = x0 + c->ml; her_dy = y + dy; }
        layout_no(c, cw, -1, -1);
        ctx_herdado = NULL;
        if (c->colapso > 0 && !vaza) {   /* o filho devolveu margem: soma à dele, colapsando */
            int ef = c->mt > c->colapso ? c->mt : c->colapso;
            int dy2 = ef > marg_ant ? ef - marg_ant : 0;
            if (dy2 > dy) dy = dy2;
        }
        w = c->l;
        (void)bw;
        /* margens automáticas: centraliza */
        int x = x0 + c->ml;
        if (e->marg[3].u == U_AUTO && e->marg[1].u == U_AUTO) x = x0 + (cw - w) / 2;
        else if (e->marg[3].u == U_AUTO) x = x0 + cw - w - c->mr;
        /* blocos que formam contexto próprio desviam dos floats */
        if (ctx->n && (e->corta || e->display == D_FLEX || e->display == D_GRID || e->display == D_TABLE)) {
            int l, r;
            bordas_flut(ctx, y + dy, c->a, x0, x0 + cw, &l, &r);
            if (l > x0 && x < l) x = l + c->ml;
        }
        c->x = x;
        c->y = y + dy;
        y = c->y + c->a;
        marg_ant = c->mb > 0 ? c->mb : 0;
        y += c->mb;
        if (c->ml + w + c->mr > *usado) *usado = c->ml + w + c->mr;
        primeiro = false;
        c = c->prox;
    }
    y = fechar_inline(n, ini, y, cw, ctx, usado);
    /* floats novos voltam para o contexto do pai */
    if (pai_ctx)
        for (int i = herdados; i < ctx->n && pai_ctx->n < 64; i++) {
            flut_t q = ctx->f[i];
            q.x0 += pdx; q.x1 += pdx; q.y0 += pdy; q.y1 += pdy;
            pai_ctx->f[pai_ctx->n++] = q;
        }
    /* a caixa cresce para conter os floats */
    if (n->e.corta || n->e.display == D_IBLOCK || n->e.flutua || n->e.display == D_CELL || fora_do_fluxo(n) || n->e.display == D_FLEX || !n->pai || !n->pai->pai)
        for (int i = 0; i < ctx->n; i++) if (ctx->f[i].y1 > y) y = ctx->f[i].y1;
    struct contexto_livre *livre = (struct contexto_livre *)ctx;   /* D681: de vuelta a la lista */
    livre->prox = mo->ctx_livres;
    mo->ctx_livres = livre;
    return y - (n->bl[0] + n->pl[0]);
}

static void por_frag(no_m *dono, frag_t *f)
{
    f->prox = NULL;
    if (dono->frags_fim) dono->frags_fim->prox = f; else dono->frags = f;
    dono->frags_fim = f;
}

static void deslocar_conteudo(no_m *n, int dy)
{
    if (!dy) return;
    for (no_m *c = n->filho; c; c = c->prox) if (!c->texto && c->e.display != D_NONE && !fora_do_fluxo(c)) c->y += dy;
    for (frag_t *f = n->frags; f; f = f->prox) f->y += dy;
}

/* ------------------------------------------------------------ flex */

typedef struct { no_m *c; int base, hip, mn, mx, fin, cruz; int linha; } fitem_t;

/* Os itens de um contentor flex ou grid, em ordem: um filho com display:contents
 * não é item, são-no os filhos dele (D271). c = NULL dá o primeiro. Sem recursão. */
static no_m *item_seg(no_m *raiz, no_m *c)
{
    no_m *q;
    if (!c) q = raiz->filho;
    else { q = c->prox; for (no_m *p = c->pai; !q && p && p != raiz; p = p->pai) q = p->prox; }
    while (q) {
        if (!q->texto && q->e.display == D_CONTENTS) {
            q->x = q->y = 0; q->l = q->a = 0;
            if (q->filho) { q = q->filho; continue; }
            no_m *s = q->prox;
            for (no_m *p = q->pai; !s && p && p != raiz; p = p->pai) s = p->prox;
            q = s;
            continue;
        }
        return q;
    }
    return NULL;
}

static int flex(no_m *n, int cw, int ch)
{
    estilo_t *e = &n->e;
    bool col = e->dir & 1;
    int gm = res_med(col ? &e->vao_l : &e->vao_c, cw, e), gc = res_med(col ? &e->vao_c : &e->vao_l, cw, e);
    if (gm < 0) gm = 0;
    if (gc < 0) gc = 0;
    int qtd = 0;
    for (no_m *c = item_seg(n, NULL); c; c = item_seg(n, c)) if (!c->texto && c->e.display != D_NONE && !fora_do_fluxo(c)) qtd++;
    if (!qtd) return 0;
    fitem_t *it = m_novo(mo, qtd * (int)sizeof(fitem_t));
    if (!it) return 0;
    int k = 0;
    for (no_m *c = item_seg(n, NULL); c && k < qtd; c = item_seg(n, c)) if (!c->texto && c->e.display != D_NONE && !fora_do_fluxo(c)) it[k++].c = c;
    for (int i = 1; i < k; i++) { fitem_t x = it[i]; int j = i - 1; while (j >= 0 && it[j].c->e.ordem > x.c->e.ordem) { it[j + 1] = it[j]; j--; } it[j + 1] = x; }
    if (e->dir & 2) for (int i = 0; i < k / 2; i++) { fitem_t x = it[i]; it[i] = it[k - 1 - i]; it[k - 1 - i] = x; }
    int x0 = n->bl[3] + n->pl[3], y0 = n->bl[0] + n->pl[0];
    /* tamanhos base */
    for (int i = 0; i < k; i++) {
        no_m *c = it[i].c; estilo_t *ce = &c->e;
        caixa_modelo(c, cw);
        int mg = col ? c->mt + c->mb : c->ml + c->mr;
        int ex = col ? extra_v(c) : extra_h(c);
        int b = res_med(&ce->base, col ? ch : cw, ce);
        if (ce->base.u == U_AUTO || b < 0) {
            int w = res_med(col ? &ce->alt : &ce->larg, col ? ch : cw, ce);
            if (w >= 0) b = ce->caixa_borda ? w : w + ex;
            else if (!col) {
                b = medir_max(c) - mg;
                if (b > cw && cw < INF) { int mn = medir_min(c) - mg; b = mn > cw ? mn : cw; }
            } else {
                int ww = res_med(&ce->larg, cw, ce);
                int lw = ww >= 0 ? (ce->caixa_borda ? ww : ww + extra_h(c)) : -1;
                if (lw < 0) { uint8_t al = ce->alinha_si ? (ce->alinha_si == 1 ? 0 : ce->alinha_si - 1) : e->alinha_itens; if (al == 0) lw = cw - c->ml - c->mr; else { int mx = medir_max(c) - c->ml - c->mr; lw = mx < cw - c->ml - c->mr ? mx : cw - c->ml - c->mr; } }
                layout_no(c, cw, lw, -1);
                b = c->a;
            }
        } else if (!ce->caixa_borda) b += ex;
        int mn = res_med(col ? &ce->min_a : &ce->min_l, col ? ch : cw, ce);
        if (mn < 0 || (col ? ce->min_a.u : ce->min_l.u) == U_AUTO) mn = 0;
        if ((col ? ce->min_a.u : ce->min_l.u) == U_PX && (col ? ce->min_a.v : ce->min_l.v) == 0 && !col && !ce->corta) {
            /* min-width automático: não encolhe abaixo do conteúdo mínimo */
            int w = res_med(&ce->larg, cw, ce);
            int mc = medir_min(c) - mg;
            if (w >= 0) {       /* com largura dada, o mínimo é o menor entre ela e o conteúdo (CSS Flexbox 4.5) */
                medida_t g = ce->larg;
                ce->larg.u = U_AUTO; c->min_c = c->max_c = -1;
                int mcc = medir_min(c) - mg;
                ce->larg = g; c->min_c = c->max_c = -1;
                int wb = ce->caixa_borda ? w : w + ex;
                mn = mcc < wb ? mcc : wb;
            } else mn = mc;
        }
        int mx = res_med(col ? &ce->max_a : &ce->max_l, col ? ch : cw, ce);
        if (mx < 0) mx = INF; else if (!ce->caixa_borda) mx += ex;
        if (mn > mx) mn = mx;
        it[i].base = b < 0 ? 0 : b;
        it[i].mn = mn; it[i].mx = mx;
        it[i].hip = it[i].base < mn ? mn : it[i].base > mx ? mx : it[i].base;
    }
    int principal = col ? (ch >= 0 ? ch : INF) : cw;
    /* linhas */
    int nlin = 0;
    {
        int usado = 0, cnt = 0;
        for (int i = 0; i < k; i++) {
            no_m *c = it[i].c;
            int o = it[i].hip + (col ? c->mt + c->mb : c->ml + c->mr);
            if (e->quebra && cnt && usado + gm + o > principal) { nlin++; usado = 0; cnt = 0; }
            usado += (cnt ? gm : 0) + o; cnt++;
            it[i].linha = nlin;
        }
        nlin++;
    }
    int cruz_total = 0;
    int pos_cruz = col ? x0 : y0;
    int conteudo_principal = 0;
    for (int L = 0, i0 = 0; L < nlin; L++) {
        int i1 = i0;
        while (i1 < k && it[i1].linha == L) i1++;
        int usado = 0, cresce = 0, encolhe = 0;
        for (int i = i0; i < i1; i++) {
            no_m *c = it[i].c;
            usado += it[i].hip + (col ? c->mt + c->mb : c->ml + c->mr) + (i > i0 ? gm : 0);
            cresce += c->e.cresce;
            encolhe += c->e.encolhe * it[i].base / 100;
        }
        int livre = (principal >= INF ? usado : principal) - usado;
        for (int i = i0; i < i1; i++) it[i].fin = it[i].hip;
        for (int volta = 0; volta < 3; volta++) {
            if (livre > 0 && cresce > 0) {
                int dist = 0, cr2 = 0;
                for (int i = i0; i < i1; i++) {
                    int g = it[i].c->e.cresce;
                    if (!g) continue;
                    int add = muldiv(livre, g, cresce);
                    int nv = it[i].fin + add;
                    if (nv > it[i].mx) nv = it[i].mx; else cr2 += g;
                    dist += nv - it[i].fin;
                    it[i].fin = nv;
                }
                livre -= dist; cresce = cr2;
                if (livre <= 1 || !dist) break;
            } else if (livre < 0 && encolhe > 0) {
                int tira = 0, en2 = 0;
                for (int i = i0; i < i1; i++) {
                    int s = it[i].c->e.encolhe * it[i].base / 100;
                    if (!s || it[i].fin <= it[i].mn) continue;
                    int sub = muldiv(-livre, s, encolhe);
                    int nv = it[i].fin - sub;
                    if (nv < it[i].mn) nv = it[i].mn; else en2 += s;
                    tira += it[i].fin - nv;
                    it[i].fin = nv;
                }
                livre += tira; encolhe = en2;
                if (livre >= -1 || !tira) break;
            } else break;
        }
        /* layout de cada item no tamanho final */
        int cruz_linha = 0;
        int cruz_def = col ? cw : (ch >= 0 && !e->quebra ? ch : -1);
        for (int i = i0; i < i1; i++) {
            no_m *c = it[i].c; estilo_t *ce = &c->e;
            if (col) {
                int ww = res_med(&ce->larg, cw, ce), lw;
                uint8_t al = ce->alinha_si ? (ce->alinha_si == 1 ? 0 : ce->alinha_si - 1) : e->alinha_itens;
                if (ww >= 0) lw = ce->caixa_borda ? ww : ww + extra_h(c);
                else if (al == 0) lw = cw - c->ml - c->mr;
                else { int mx = medir_max(c) - c->ml - c->mr; lw = mx < cw - c->ml - c->mr ? mx : cw - c->ml - c->mr; }
                layout_no(c, cw, lw, it[i].fin != it[i].base || ce->alt.u != U_AUTO ? it[i].fin : -1);
                it[i].cruz = c->l + c->ml + c->mr;
            } else {
                layout_no(c, cw, it[i].fin, -1);
                it[i].cruz = c->a + c->mt + c->mb;
            }
            if (it[i].cruz > cruz_linha) cruz_linha = it[i].cruz;
        }
        if (cruz_def >= 0 && nlin == 1) cruz_linha = cruz_def;
        /* alinhamento no eixo principal */
        int soma = 0, autos = 0;
        for (int i = i0; i < i1; i++) {
            no_m *c = it[i].c;
            soma += (col ? c->a + c->mt + c->mb : c->l + c->ml + c->mr) + (i > i0 ? gm : 0);
            if (!col) autos += (c->e.marg[3].u == U_AUTO) + (c->e.marg[1].u == U_AUTO);
            else autos += (c->e.marg[0].u == U_AUTO) + (c->e.marg[2].u == U_AUTO);
        }
        int resta = (principal >= INF ? soma : principal) - soma;
        int pos = 0, entre = 0;
        int nitens = i1 - i0;
        if (resta > 0 && !autos) {
            switch (e->justifica) {
            case 1: pos = resta / 2; break;
            case 2: pos = resta; break;
            case 4: entre = nitens > 1 ? resta / (nitens - 1) : 0; break;
            case 5: entre = resta / nitens; pos = entre / 2; break;
            case 6: entre = resta / (nitens + 1); pos = entre; break;
            default: break;
            }
        }
        int cursor = (col ? y0 : x0) + pos;
        for (int i = i0; i < i1; i++) {
            no_m *c = it[i].c; estilo_t *ce = &c->e;
            int ma = 0, mb2 = 0;
            if (resta > 0 && autos) {
                int fat = resta / autos;
                if (!col) { if (ce->marg[3].u == U_AUTO) ma = fat; if (ce->marg[1].u == U_AUTO) mb2 = fat; }
                else { if (ce->marg[0].u == U_AUTO) ma = fat; if (ce->marg[2].u == U_AUTO) mb2 = fat; }
            }
            uint8_t al = ce->alinha_si ? (ce->alinha_si == 1 ? 0 : ce->alinha_si - 1) : e->alinha_itens;
            if (col) {
                c->y = cursor + c->mt + ma;
                int livre_c = cruz_linha - (c->l + c->ml + c->mr);
                int dx = al == 1 ? livre_c / 2 : al == 2 ? livre_c : 0;
                if (ce->marg[3].u == U_AUTO && ce->marg[1].u == U_AUTO) dx = livre_c / 2;
                c->x = pos_cruz + c->ml + (dx > 0 ? dx : 0);
                cursor = c->y + c->a + c->mb + mb2 + gm + entre;
            } else {
                c->x = cursor + c->ml + ma;
                int livre_c = cruz_linha - (c->a + c->mt + c->mb);
                if (al == 0 && ce->alt.u == U_AUTO && livre_c > 0) {
                    layout_no(c, cw, c->l, cruz_linha - c->mt - c->mb);
                    livre_c = 0;
                }
                int dy = al == 1 ? livre_c / 2 : al == 2 ? livre_c : 0;
                if (ce->marg[0].u == U_AUTO && ce->marg[2].u == U_AUTO) dy = livre_c / 2;
                c->y = pos_cruz + c->mt + (dy > 0 ? dy : 0);
                cursor = c->x + c->l + c->mr + mb2 + gm + entre;
            }
        }
        int fim_principal = cursor - (col ? y0 : x0) - gm - entre;
        if (fim_principal > conteudo_principal) conteudo_principal = fim_principal;
        pos_cruz += cruz_linha + gc;
        cruz_total += cruz_linha + (L ? gc : 0);
        i0 = i1;
    }
    /* align-content (D271): com várias linhas e o eixo transversal definido, o que sobra reparte-se entre elas */
    int cruz_dada = col ? cw : ch;
    if (e->quebra && cruz_dada >= 0 && cruz_dada < INF && cruz_dada > cruz_total) {
        int sobra = cruz_dada - cruz_total, pos = 0, entre = 0;
        switch (e->alinha_conteudo) {
        case 1: pos = sobra / 2; break;
        case 2: pos = sobra; break;
        case 3: break;
        case 4: entre = nlin > 1 ? sobra / (nlin - 1) : 0; break;
        case 5: entre = sobra / nlin; pos = entre / 2; break;
        case 6: entre = sobra / (nlin + 1); pos = entre; break;
        default: entre = sobra / nlin; break;       /* normal/stretch: cada linha fica com a sua parte */
        }
        for (int i = 0; i < k; i++) { int d = pos + it[i].linha * entre; if (col) it[i].c->x += d; else it[i].c->y += d; }
        cruz_total = cruz_dada;
    }
    return col ? (ch >= 0 ? ch : conteudo_principal) : cruz_total;
}

/* ------------------------------------------------------------ grid */

static int grid(no_m *n, int cw)
{
    estilo_t *e = &n->e;
    int gcol = res_med(&e->vao_c, cw, e), glin = res_med(&e->vao_l, cw, e);
    if (gcol < 0) gcol = 0;
    if (glin < 0) glin = 0;
    medida_t tr[MAX_TRILHAS]; int nt = 0;
    if (e->n_col && e->col_rep_auto) {
        int mn = res_med(&e->col[0], cw, e);
        if (mn <= 0) mn = 100;
        nt = (cw + gcol) / (mn + gcol);
        if (nt < 1) nt = 1;
        if (nt > MAX_TRILHAS) nt = MAX_TRILHAS;
        for (int i = 0; i < nt; i++) { tr[i].u = U_FR; tr[i].v = 100; }
    } else if (e->n_col) { nt = e->n_col; memcpy(tr, e->col, sizeof(medida_t) * (size_t)nt); }
    else { nt = 1; tr[0].u = U_FR; tr[0].v = 100; }
    int qtd = 0;
    for (no_m *c = item_seg(n, NULL); c; c = item_seg(n, c)) if (!c->texto && c->e.display != D_NONE && !fora_do_fluxo(c)) qtd++;
    if (!qtd) return 0;
    /* D271: auto-fit não guarda as colunas vazias; grid-auto-flow: column sem colunas dadas faz uma por item */
    if (e->n_col && e->col_rep_auto == 2 && qtd < nt) nt = qtd;
    int lin_fluxo = 0;
    if (e->fluxo_col && !e->n_col && !e->areas) {
        lin_fluxo = e->n_lin ? e->n_lin : 1;
        nt = (qtd + lin_fluxo - 1) / lin_fluxo;
        if (nt > MAX_TRILHAS) nt = MAX_TRILHAS;
        for (int i = 0; i < nt; i++) { tr[i].u = U_AUTO; tr[i].v = 0; }
    }
    typedef struct { no_m *c; int lin, col, span, lspan; } gi_t;
    /* áreas nomeadas: "a a b" "c c b" */
    char *anome[24]; int ar0[24], ac0[24], ar1[24], ac1[24], nareas = 0, acols = 0;
    if (e->areas) {
        int lin = 0;
        for (const char *q = e->areas; *q;) {
            while (*q && *q != '"' && *q != '\'') q++;
            if (!*q) break;
            char aspa = *q++;
            int col = 0;
            while (*q && *q != aspa) {
                while (*q == ' ') q++;
                const char *w0 = q;
                while (*q && *q != ' ' && *q != aspa) q++;
                int tw = (int)(q - w0);
                if (!tw) continue;
                if (!(tw == 1 && w0[0] == '.')) {
                    int f = -1;
                    for (int z = 0; z < nareas; z++) if ((int)tam_texto(anome[z]) == tw && !memcmp(anome[z], w0, (size_t)tw)) f = z;
                    if (f < 0 && nareas < 24) { f = nareas++; anome[f] = m_dup(mo, w0, tw); ar0[f] = lin; ac0[f] = col; ar1[f] = lin; ac1[f] = col; }
                    if (f >= 0) { if (lin > ar1[f]) ar1[f] = lin; if (col > ac1[f]) ac1[f] = col; }
                }
                col++;
            }
            if (*q) q++;
            if (col > acols) acols = col;
            lin++;
        }
        if (acols > nt) {
            for (int i = nt; i < acols && i < MAX_TRILHAS; i++) { tr[i].u = U_FR; tr[i].v = 100; }
            nt = acols > MAX_TRILHAS ? MAX_TRILHAS : acols;
        }
    }
    gi_t *it = m_novo(mo, qtd * (int)sizeof(gi_t));
    int max_lin = qtd * 2 + 8;
    uint32_t *ocup = m_novo(mo, max_lin * 4);
    if (!it || !ocup) return 0;
    int k = 0, cl = 0, cc = 0;
    for (no_m *c = item_seg(n, NULL); c && k < qtd; c = item_seg(n, c)) {
        if (c->texto || c->e.display == D_NONE || fora_do_fluxo(c)) continue;
        int span = c->e.g_span < 0 ? nt : c->e.g_span;
        int ini = c->e.g_ini > 0 ? c->e.g_ini - 1 : -1;
        int lin_fixa = c->e.g_lin > 0 ? c->e.g_lin - 1 : -1, lspan = c->e.g_lspan > 0 ? c->e.g_lspan : 1;
        if (lin_fluxo && ini < 0 && lin_fixa < 0 && !c->e.area) { ini = k / lin_fluxo; lin_fixa = k % lin_fluxo; span = 1; }
        if (c->e.area) for (int z = 0; z < nareas; z++) if (igual(anome[z], c->e.area)) {
            ini = ac0[z]; span = ac1[z] - ac0[z] + 1; lin_fixa = ar0[z]; lspan = ar1[z] - ar0[z] + 1;
        }
        if (span > nt) span = nt;
        if (ini >= nt) ini = nt - 1;
        if (ini >= 0 && ini + span > nt) span = nt - ini;
        if (c->e.g_span < 0 && ini > 0) span = nt - ini;
        if (span < 1) span = 1;
        uint32_t mask = ((span >= 32 ? 0xFFFFFFFFu : (1u << span) - 1));
        int lin = -1, col = -1;
        if (lin_fixa >= 0 && lin_fixa < max_lin) {
            lin = lin_fixa;
            col = ini >= 0 ? ini : 0;
            if (ini < 0) while (col + span <= nt && (ocup[lin] & (mask << col))) col++;
            if (col + span > nt) col = 0;
        } else {
            for (;;) {
                if (cl >= max_lin) { cl = max_lin - 1; break; }
                int cc2 = ini >= 0 ? ini : cc;
                if (ini >= 0 && cc2 < cc) { cl++; cc = 0; continue; }
                if (cc2 + span > nt) { cl++; cc = 0; continue; }
                if (ocup[cl] & (mask << cc2)) { if (ini >= 0) { cl++; cc = 0; } else cc++; continue; }
                lin = cl; col = cc2;
                cc = cc2 + span;
                break;
            }
            if (lin < 0) { lin = cl; col = 0; }
        }
        for (int z = 0; z < lspan && lin + z < max_lin; z++) ocup[lin + z] |= mask << col;
        it[k].c = c; it[k].lin = lin; it[k].col = col; it[k].span = span; it[k].lspan = lspan;
        k++;
    }
    /* larguras das trilhas */
    int w[MAX_TRILHAS], fixo = gcol * (nt - 1), fr = 0;
    for (int i = 0; i < nt; i++) {
        w[i] = 0;
        if (tr[i].u == U_FR) { fr += tr[i].v; continue; }
        if (tr[i].u == U_AUTO || tr[i].u == U_MAXC || tr[i].u == U_MINC || tr[i].u == U_FIT) {
            for (int q = 0; q < k; q++) if (it[q].col == i && it[q].span == 1) { int x = tr[i].u == U_MINC ? medir_min(it[q].c) : medir_max(it[q].c); if (x > w[i]) w[i] = x; }
        } else { int x = res_med(&tr[i], cw, e); w[i] = x < 0 ? 0 : x; }
        fixo += w[i];
    }
    int sobra = cw - fixo;
    if (sobra < 0 && fr == 0) {   /* encolhe as auto */
        int autos = 0;
        for (int i = 0; i < nt; i++) if (tr[i].u == U_AUTO) autos += w[i];
        if (autos > 0) for (int i = 0; i < nt; i++) if (tr[i].u == U_AUTO) w[i] += muldiv(sobra, w[i], autos);
    }
    if (fr) for (int i = 0; i < nt; i++) if (tr[i].u == U_FR) { w[i] = sobra > 0 ? muldiv(sobra, tr[i].v, fr) : 0; }
    else if (sobra > 0 && cw < INF) {     /* sem fr, as colunas auto esticam para encher (justify-content: normal) */
        int autos = 0;
        for (int i = 0; i < nt; i++) if (tr[i].u == U_AUTO) autos++;
        if (autos) for (int i = 0, falta = sobra; i < nt; i++) if (tr[i].u == U_AUTO) { int d = falta / autos; w[i] += d; falta -= d; autos--; }
    }
    int xs[MAX_TRILHAS + 1];
    xs[0] = n->bl[3] + n->pl[3];
    for (int i = 0; i < nt; i++) xs[i + 1] = xs[i] + w[i] + gcol;
    /* layout e alturas das linhas */
    int nlin = 0;
    for (int q = 0; q < k; q++) if (it[q].lin + it[q].lspan > nlin) nlin = it[q].lin + it[q].lspan;
    int *alt = m_novo(mo, (nlin + 1) * 4);
    if (!alt) return 0;
    for (int q = 0; q < k; q++) {
        no_m *c = it[q].c;
        int ww = xs[it[q].col + it[q].span] - xs[it[q].col] - gcol;
        caixa_modelo(c, ww);
        int lw = res_med(&c->e.larg, ww, &c->e);
        int lar = lw >= 0 ? (c->e.caixa_borda ? lw : lw + extra_h(c)) : ww - c->ml - c->mr;
        if (lar > ww - c->ml - c->mr && lw < 0) lar = ww - c->ml - c->mr;
        uint8_t ju = c->e.just_si ? (c->e.just_si == 4 ? 0 : c->e.just_si) : e->just_itens;
        if (ju && lw < 0) { int mx = medir_max(c) - c->ml - c->mr; if (mx < lar) lar = mx; }     /* justify-items: a largura é a do conteúdo */
        layout_no(c, ww, lar, -1);
        int h = c->a + c->mt + c->mb;
        if (it[q].lspan <= 1 && h > alt[it[q].lin]) alt[it[q].lin] = h;
    }
    for (int q = 0; q < k; q++) {   /* quem ocupa várias linhas empurra a última */
        if (it[q].lspan <= 1) continue;
        int h = it[q].c->a + it[q].c->mt + it[q].c->mb, soma = 0, ult = it[q].lin + it[q].lspan - 1;
        if (ult >= nlin) ult = nlin - 1;
        for (int L = it[q].lin; L <= ult; L++) soma += alt[L] + (L < ult ? glin : 0);
        if (h > soma) alt[ult] += h - soma;
    }
    /* D271: grid-template-rows e grid-auto-rows: as linhas com medida dada ficam com ela; as fr repartem a altura do contentor */
    if (e->n_lin || e->lin_auto.u != U_AUTO) {
        int H = res_med(&e->alt, -1, e);
        if (H >= 0 && e->caixa_borda) H -= extra_v(n);
        if (nlin < e->n_lin && e->n_lin <= nlin + 8) {      /* linhas declaradas e vazias também ocupam */
            int *a2 = m_novo(mo, (e->n_lin + 1) * 4);
            if (!a2) return 0;
            memcpy(a2, alt, (size_t)nlin * 4);
            alt = a2; nlin = e->n_lin;
        }
        int fixo_v = glin * (nlin - 1), fr_v = 0;
        for (int L = 0; L < nlin; L++) {
            const medida_t *md = L < e->n_lin ? &e->lin[L] : &e->lin_auto;
            if (md->u == U_FR) { fr_v += md->v; if (H < 0) fixo_v += alt[L]; continue; }
            int v = md->u == U_AUTO || md->u == U_MAXC || md->u == U_MINC || md->u == U_FIT ? -1 : res_med(md, H, e);
            if (v >= 0) alt[L] = v;
            fixo_v += alt[L];
        }
        if (fr_v && H >= 0) {
            int sob = H - fixo_v;
            for (int L = 0; L < nlin; L++) { const medida_t *md = L < e->n_lin ? &e->lin[L] : &e->lin_auto; if (md->u == U_FR) { int v = sob > 0 ? muldiv(sob, md->v, fr_v) : 0; if (v > alt[L] || sob > 0) alt[L] = v; } }
        }
    }
    int y = n->bl[0] + n->pl[0];
    int *ys = m_novo(mo, (nlin + 1) * 4);
    if (!ys) return 0;
    for (int L = 0; L < nlin; L++) { ys[L] = y; y += alt[L] + (L + 1 < nlin ? glin : 0); }
    for (int q = 0; q < k; q++) {
        no_m *c = it[q].c;
        int ww = xs[it[q].col + it[q].span] - xs[it[q].col] - gcol;
        int alt_area = ys[it[q].lin + it[q].lspan - 1 < nlin ? it[q].lin + it[q].lspan - 1 : nlin - 1] + alt[it[q].lin + it[q].lspan - 1 < nlin ? it[q].lin + it[q].lspan - 1 : nlin - 1] - ys[it[q].lin];
        int livre = alt_area - (c->a + c->mt + c->mb);
        uint8_t al = c->e.alinha_si ? (c->e.alinha_si == 1 ? 0 : c->e.alinha_si - 1) : e->alinha_itens;
        if (livre > 0 && al == 0 && c->e.alt.u == U_AUTO) { layout_no(c, ww, c->l, alt_area - c->mt - c->mb); livre = 0; }
        int dx = 0;
        uint8_t ju = c->e.just_si ? (c->e.just_si == 4 ? 0 : c->e.just_si) : e->just_itens;
        if (ju == 2) dx = (ww - c->l - c->ml - c->mr) / 2;
        else if (ju == 3) dx = ww - c->l - c->ml - c->mr;
        if (e->justifica == 1 || (c->e.marg[3].u == U_AUTO && c->e.marg[1].u == U_AUTO)) dx = (ww - c->l - c->ml - c->mr) / 2;
        c->x = xs[it[q].col] + c->ml + (dx > 0 ? dx : 0);
        c->y = ys[it[q].lin] + c->mt + (al == 1 ? livre / 2 : al == 2 ? livre : 0);
    }
    return y - (n->bl[0] + n->pl[0]);
}

/* ------------------------------------------------------------ tabela */

#define MAX_COLS 32
typedef struct { no_m *c; int r, col, cs, rs; } cel_t;     /* una celda de tabla: fila, columna y huecos que ocupa (D489) */
static int tabela(no_m *n, int cw, int ch)
{
    /* D681: primero se cuentan filas y celdas, y los vectores se piden de ese tamaño. Antes se pedían
     * 88 KB a la arena en cada llamada, y el clearfix de Bootstrap (::before y ::after con
     * display:table, vacíos) llama a tabela() cientos de veces por maquetación: 5,6 MB por
     * maquetación en una tienda sencilla, que solo se devolvían al cerrar la página. */
    enum { CEL_MAX = 4096 };
    int nl_max = 0, cel_max = 0;
    for (no_m *c = n->filho; c && nl_max < 1024; c = c->prox) {
        if (c->texto || c->e.display == D_NONE || c->e.display == D_CAPTION) continue;
        if (c->e.display == D_ROWGROUP) {
            for (no_m *r = c->filho; r && nl_max < 1024; r = r->prox)
                if (!r->texto && r->e.display == D_ROW) { nl_max++; for (no_m *q = r->filho; q; q = q->prox) if (!q->texto && q->e.display != D_NONE) cel_max++; }
            continue;
        }
        nl_max++;
        if (c->e.display == D_ROW) for (no_m *q = c->filho; q; q = q->prox) if (!q->texto && q->e.display != D_NONE) cel_max++;
    }
    if (cel_max > CEL_MAX) cel_max = CEL_MAX;
    /* linhas */
    no_m **linhas = m_novo(mo, (nl_max + 1) * (int)sizeof(no_m *)), **grupo_de = m_novo(mo, (nl_max + 1) * (int)sizeof(no_m *)); int nl = 0;
    if (!linhas || !grupo_de) return 0;
    no_m *legenda = NULL;
    for (no_m *c = n->filho; c && nl < 1024; c = c->prox) {
        if (c->texto || c->e.display == D_NONE) continue;
        if (c->e.display == D_CAPTION) { legenda = c; continue; }
        if (c->e.display == D_ROWGROUP) {
            for (no_m *r = c->filho; r && nl < 1024; r = r->prox) if (!r->texto && r->e.display == D_ROW) { grupo_de[nl] = c; linhas[nl++] = r; }
            continue;
        }
        if (c->e.display == D_ROW) { grupo_de[nl] = NULL; linhas[nl++] = c; continue; }
        /* outra coisa: vira uma linha de uma célula */
        grupo_de[nl] = NULL; linhas[nl++] = c;
    }
    /* espaço entre células: border-spacing; <table> sem CSS usa cellspacing (padrão 2); display:table em outro elemento, 0 */
    int esp = 0;
    if (n->e.colapsa) esp = 0;
    else if (n->e.esp_cel) esp = n->e.esp_cel - 1;
    else if (igual(n->tag, "table")) { const char *cs = atributo_m(n, "cellspacing"); int u; esp = cs ? num100(cs, (int)tam_texto(cs), &u) / 100 : 2; if (esp < 0) esp = 0; }
    int cmax[MAX_COLS], cmin[MAX_COLS], cpct[MAX_COLS], ncol = 0;
    memset(cmax, 0, sizeof cmax); memset(cmin, 0, sizeof cmin); memset(cpct, 0, sizeof cpct);
    /* Las celdas, con su columna, su fila y cuánto ocupan (colspan, rowspan): una rejilla de ocupación
     * deja pasar las celdas de las filas siguientes por los huecos que dejan los rowspan (D489). */
    cel_t *cel = m_novo(mo, (cel_max + 1) * (int)sizeof(cel_t));
    uint8_t *occ = m_novo(mo, (nl + 1) * MAX_COLS);
    if (!cel || !occ) return 0;
    int ncel = 0;
    for (int r = 0; r < nl; r++) {
        int col = 0;
        if (linhas[r]->e.display != D_ROW) { int a = medir_max(linhas[r]), b = medir_min(linhas[r]); if (a > cmax[0]) cmax[0] = a; if (b > cmin[0]) cmin[0] = b; if (ncol < 1) ncol = 1; continue; }
        for (no_m *c = linhas[r]->filho; c; c = c->prox) {
            if (c->texto || c->e.display == D_NONE) continue;
            while (col < MAX_COLS && occ[r * MAX_COLS + col]) col++;
            if (col >= MAX_COLS || ncel >= cel_max) break;
            const char *cs = atributo_m(c, "colspan"), *rsp = atributo_m(c, "rowspan");
            int u, span = cs ? num100(cs, (int)tam_texto(cs), &u) / 100 : 1;
            int rs = rsp ? num100(rsp, (int)tam_texto(rsp), &u) / 100 : 1;
            if (span < 1) span = 1;
            if (col + span > MAX_COLS) span = MAX_COLS - col;
            if (rs < 1 && rsp) rs = nl - r;          /* rowspan="0": hasta el final del grupo */
            if (rs < 1) rs = 1;
            if (r + rs > nl) rs = nl - r;
            for (int k = 1; k < rs; k++) if (grupo_de[r + k] != grupo_de[r] || linhas[r + k]->e.display != D_ROW) { rs = k; break; }
            for (int k = 0; k < rs; k++) for (int q = 0; q < span; q++) occ[(r + k) * MAX_COLS + col + q] = 1;
            cel[ncel].c = c; cel[ncel].r = r; cel[ncel].col = col; cel[ncel].cs = span; cel[ncel].rs = rs; ncel++;
            col += span;
            if (col > ncol) ncol = col;
        }
    }
    if (!ncol) ncol = 1;
    /* medidas: primero las columnas de un solo hueco; luego, de span en span, lo que no cabe se reparte
     * entre las columnas que la celda cubre en proporción a su ancho (como el ajuste de columnas de CSS) */
    for (int k = 0; k < ncel; k++) {
        no_m *c = cel[k].c;
        int a = medir_max(c), b = medir_min(c);
        if (cel[k].cs != 1) continue;
        int col = cel[k].col;
        if (a > cmax[col]) cmax[col] = a;
        if (b > cmin[col]) cmin[col] = b;
        if (c->e.larg.u == U_PCT && c->e.larg.v / 100 > cpct[col]) cpct[col] = c->e.larg.v / 100;
    }
    for (int s = 2; s <= ncol; s++) {
        for (int k = 0; k < ncel; k++) {
            if (cel[k].cs != s) continue;
            int col = cel[k].col;
            for (int pasada = 0; pasada < 2; pasada++) {
                int *v = pasada ? cmin : cmax;
                int need = (pasada ? medir_min(cel[k].c) : medir_max(cel[k].c)) - esp * (s - 1), cur = 0;
                for (int q = col; q < col + s; q++) cur += v[q];
                if (cur >= need) continue;
                int falta = need - cur;
                for (int q = col; q < col + s; q++) {
                    int parte = cur ? muldiv(falta, v[q], cur) : falta / s;
                    v[q] += parte;
                }
            }
        }
    }
    int smax = 0, smin = 0;
    for (int i = 0; i < ncol; i++) { if (cmin[i] > cmax[i]) cmax[i] = cmin[i]; smax += cmax[i]; smin += cmin[i]; }
    int disp = cw - esp * (ncol + 1);
    int largura_def = res_med(&n->e.larg, -1, &n->e) >= 0 || n->e.larg.u == U_PCT || n->e.larg.u == U_CALC;
    int w[MAX_COLS];
    bool fija = n->e.tfixa && largura_def;
    if (fija) {
        /* table-layout: fixed: las anchuras salen de la primera fila; las columnas sin ancho se reparten lo que sobra */
        int fijo = 0, libres = 0, primera = -1;
        for (int r = 0; r < nl && primera < 0; r++) if (linhas[r]->e.display == D_ROW) primera = r;
        for (int i = 0; i < ncol; i++) w[i] = -1;
        for (int k = 0; k < ncel; k++) {
            if (cel[k].r != primera) continue;
            no_m *c = cel[k].c;
            int fw = res_med(&c->e.larg, -1, &c->e);
            if (c->e.larg.u == U_PCT) fw = muldiv(disp, c->e.larg.v, 10000) - (c->e.caixa_borda ? 0 : 0);
            else if (fw >= 0) { caixa_modelo(c, cw); if (!c->e.caixa_borda) fw += extra_h(c); }
            if (fw < 0) continue;
            int porcol = (fw - esp * (cel[k].cs - 1)) / cel[k].cs;
            for (int q = cel[k].col; q < cel[k].col + cel[k].cs; q++) w[q] = porcol;
        }
        for (int i = 0; i < ncol; i++) { if (w[i] >= 0) fijo += w[i]; else libres++; }
        for (int i = 0; i < ncol; i++) if (w[i] < 0) { w[i] = libres ? (disp - fijo > 0 ? (disp - fijo) / libres : 0) : 0; }
        if (!libres && fijo < disp && fijo > 0) { int tot = fijo; for (int i = 0; i < ncol; i++) w[i] += muldiv(disp - tot, w[i], tot); }
    } else {
        int pctsum = 0, fijo_pct = 0, sx_max = 0, sx_min = 0;
        bool es_pct[MAX_COLS];
        for (int i = 0; i < ncol; i++) es_pct[i] = false;
        if (largura_def) for (int i = 0; i < ncol; i++) if (cpct[i] > 0 && pctsum + cpct[i] <= 100) { es_pct[i] = true; pctsum += cpct[i]; }
        for (int i = 0; i < ncol; i++) {
            if (es_pct[i]) { w[i] = muldiv(disp, cpct[i], 100); if (w[i] < cmin[i]) w[i] = cmin[i]; fijo_pct += w[i]; }
            else { sx_max += cmax[i]; sx_min += cmin[i]; }
        }
        int disp2 = disp - fijo_pct;
        if (sx_max <= disp2) {
            int extra = largura_def ? disp2 - sx_max : 0;
            for (int i = 0; i < ncol; i++) if (!es_pct[i]) w[i] = cmax[i] + (sx_max ? muldiv(extra, cmax[i], sx_max) : extra / ncol);
        } else if (sx_min >= disp2) {
            for (int i = 0; i < ncol; i++) if (!es_pct[i]) w[i] = cmin[i];
        } else {
            int d = sx_max - sx_min;
            for (int i = 0; i < ncol; i++) if (!es_pct[i]) w[i] = cmin[i] + (d ? muldiv(disp2 - sx_min, (cmax[i] - cmin[i]), d) : 0);
        }
    }
    int xs[MAX_COLS + 1];
    xs[0] = n->bl[3] + n->pl[3] + esp;
    for (int i = 0; i < ncol; i++) xs[i + 1] = xs[i] + w[i] + esp;
    int y = n->bl[0] + n->pl[0];
    int largura_tab = xs[ncol] - (n->bl[3] + n->pl[3]);
    if (legenda) {
        layout_no(legenda, largura_tab, largura_tab - legenda->ml - legenda->mr, -1);
        legenda->x = n->bl[3] + n->pl[3] + legenda->ml; legenda->y = y + legenda->mt;
        y += legenda->a + legenda->mt + legenda->mb;
    }
    y += esp;
    /* las celdas se maquetan todas con el ancho de sus columnas; así se sabe lo alto que es cada una
     * antes de repartir las alturas de las filas (las de rowspan reparten su exceso en la última) */
    int *ha_fila = m_novo(mo, (nl + 1) * 4);
    if (!ha_fila) return 0;
    for (int r = 0; r < nl; r++) if (linhas[r]->e.display == D_ROW) { int hm = res_med(&linhas[r]->e.alt, -1, &linhas[r]->e); ha_fila[r] = hm > 0 ? hm : 0; }
    for (int k = 0; k < ncel; k++) {
        no_m *c = cel[k].c;
        int cwid = xs[cel[k].col + cel[k].cs] - xs[cel[k].col] - esp;
        layout_no(c, cwid, cwid, -1);
        c->x = xs[cel[k].col]; c->y = 0;
        if (cel[k].rs == 1 && c->a > ha_fila[cel[k].r]) ha_fila[cel[k].r] = c->a;
    }
    for (int k = 0; k < ncel; k++) {
        if (cel[k].rs <= 1) continue;
        int avail = esp * (cel[k].rs - 1);
        for (int q = cel[k].r; q < cel[k].r + cel[k].rs; q++) avail += ha_fila[q];
        if (cel[k].c->a > avail) ha_fila[cel[k].r + cel[k].rs - 1] += cel[k].c->a - avail;
    }
    int kc = 0;     /* siguiente celda (están en orden de fila) */
    no_m *grupo_atual = NULL; int y_grupo = 0;
    for (int r = 0; r < nl; r++) {
        no_m *L = linhas[r];
        if (grupo_de[r] != grupo_atual) {
            if (grupo_atual) grupo_atual->a = y - y_grupo;
            grupo_atual = grupo_de[r];
            if (grupo_atual) { caixa_modelo(grupo_atual, cw); grupo_atual->x = 0; grupo_atual->y = y; grupo_atual->l = largura_tab; y_grupo = y; }
        }
        int oy = grupo_atual ? grupo_atual->y : 0;
        caixa_modelo(L, cw);
        L->x = 0; L->y = y - oy; L->l = largura_tab;
        int ha = 0;
        if (L->e.display != D_ROW) {
            layout_no(L, largura_tab, largura_tab - 2 * esp, -1);
            L->x = xs[0]; L->y = y - oy;
            ha = L->a;
        } else {
            ha = ha_fila[r];
            while (kc < ncel && cel[kc].r == r) {
                no_m *c = cel[kc].c;
                int alto = ha_fila[r];
                for (int q = 1; q < cel[kc].rs; q++) alto += ha_fila[r + q] + esp;
                int dy = alto - c->a;
                int va = c->e.vert ? c->e.vert : 1;
                c->a = alto;
                if (va == 1) deslocar_conteudo(c, dy / 2);
                else if (va == 3) deslocar_conteudo(c, dy);
                kc++;
            }
        }
        L->a = ha;
        y += ha + esp;
    }
    if (grupo_atual) grupo_atual->a = y - y_grupo;
    /* altura definida maior que o conteúdo: a sobra vai para as linhas (por igual), como no navegador */
    int conteudo = y - (n->bl[0] + n->pl[0]);
    if (ch > conteudo && nl > 0 && !legenda) {
        int sobra = ch - conteudo, acum = 0, acum_g = 0;   /* acum: desde o início; acum_g: dentro do grupo atual */
        for (int r = 0; r < nl; r++) {
            no_m *L = linhas[r];
            int dr = sobra / nl + (r < sobra % nl ? 1 : 0);
            if (grupo_de[r]) {
                if (r == 0 || grupo_de[r - 1] != grupo_de[r]) { grupo_de[r]->y += acum; acum_g = 0; }
                L->y += acum_g; grupo_de[r]->a += dr; acum_g += dr;
            } else L->y += acum;
            L->a += dr;
            if (L->e.display == D_CELL) {   /* célula solta (linha anônima) */
                int va = L->e.vert ? L->e.vert : 1;
                if (va == 1) deslocar_conteudo(L, dr / 2); else if (va == 3) deslocar_conteudo(L, dr);
            }
            if (L->e.display == D_ROW)
                for (no_m *c = L->filho; c; c = c->prox) {
                    if (c->texto || c->e.display != D_CELL) continue;
                    int va = c->e.vert ? c->e.vert : 1;
                    c->a += dr;
                    if (va == 1) deslocar_conteudo(c, dr / 2); else if (va == 3) deslocar_conteudo(c, dr);
                }
            acum += dr;
        }
        conteudo = ch;
    }
    n->l = largura_tab + n->bl[3] + n->pl[3] + n->bl[1] + n->pl[1];
    return conteudo;
}

/* ------------------------------------------------------------ nó */

static void layout_conteudo(no_m *n, int cw, int ch)
{
    estilo_t *e = &n->e;
    n->frags = n->frags_fim = NULL;
    n->colapso = 0;
    int usado = 0, h;
    int nl, na;
    if (tamanho_natural(n, &nl, &na)) {
        if (igual(n->tag, "img") && nl > 0) h = muldiv(na, cw, nl);
        else h = na;
        if (!igual(n->tag, "select") && !igual(n->tag, "input") && !igual(n->tag, "textarea") && !igual(n->tag, "video") && !igual(n->tag, "iframe")) {}
        n->a = h;
        return;
    }
    switch (e->display) {
    case D_FLEX: case D_IFLEX: h = flex(n, cw, ch); break;
    case D_GRID: h = grid(n, cw); break;
    case D_TABLE: h = tabela(n, cw, ch); break;
    default: h = fluxo(n, cw, &usado); break;
    }
    n->a = h;
}

static int layout_no(no_m *n, int cw, int forca_l, int forca_a)
{
    estilo_t *e = &n->e;
    caixa_modelo(n, cw);
    int w;
    int ex = extra_h(n);
    if (forca_l >= 0) w = forca_l;
    else {
        int cwid = res_med(&e->larg, cw, e);
        if (cwid >= 0) w = e->caixa_borda ? cwid : cwid + ex;
        else if (e->larg.u == U_FIT || e->larg.u == U_MAXC || e->larg.u == U_MINC) {      /* D271: a largura é a do conteúdo */
            int mx = medir_max(n) - n->ml - n->mr, mn = medir_min(n) - n->ml - n->mr, d = cw - n->ml - n->mr;
            w = e->larg.u == U_MAXC ? mx : e->larg.u == U_MINC ? mn : (mx < d ? mx : (mn > d ? mn : d));
        }
        else if (eh_bloco(e->display) && e->display != D_TABLE && e->display != D_IBLOCK && !e->flutua && !fora_do_fluxo(n)) w = cw - n->ml - n->mr;
        else {
            int mx = medir_max(n) - n->ml - n->mr, mn = medir_min(n) - n->ml - n->mr, d = cw - n->ml - n->mr;
            w = mx < d ? mx : (mn > d ? mn : d);
            if (e->display == D_TABLE && (e->larg.u == U_PCT)) w = d;
        }
        int mw = res_med(&e->max_l, cw, e);
        if (mw >= 0) { if (!e->caixa_borda) mw += ex; if (w > mw) w = mw; }
        int nw = res_med(&e->min_l, cw, e);
        if (nw > 0) { if (!e->caixa_borda) nw += ex; if (w < nw) w = nw; }
    }
    if (w < ex) w = ex;
    n->l = w;
    int ccw = w - ex;
    int h = forca_a >= 0 ? forca_a : -1;
    if (h < 0) {
        int hh = res_med(&e->alt, -1, e);
        bool alt_pct = e->alt.u == U_PCT || e->alt.u == U_CALC;
        if (alt_pct && n->pai && n->pai->alt_def && !fora_do_fluxo(n)) hh = res_med(&e->alt, n->pai->alt_def - 1, e);
        else if (alt_pct && n->pai && n->pai->e.alt.u == U_PX) hh = res_med(&e->alt, n->pai->e.alt.v, e);
        if (alt_pct && (igual(n->tag, "html") || igual(n->tag, "body"))) hh = res_med(&e->alt, mo->vh, e);
        if (hh >= 0) h = e->caixa_borda ? hh : hh + extra_v(n);
        else if (e->razao_l > 0 && e->razao_a > 0 && e->alt.u == U_AUTO && !igual(n->tag, "img")) {     /* aspect-ratio (D271) */
            h = e->caixa_borda ? muldiv(w, e->razao_a, e->razao_l) : muldiv(ccw, e->razao_a, e->razao_l) + extra_v(n);
        }
    }
    if (h >= 0 && h < extra_v(n)) h = extra_v(n);   /* border-box nunca fica menor que bordas + padding */
    int ch = h >= 0 ? h - extra_v(n) : -1;
    n->alt_def = ch >= 0 ? ch + 1 : 0;
    layout_conteudo(n, ccw, ch);
    int ah = n->a + extra_v(n);
    if (e->display == D_TABLE) w = n->l;
    if (h >= 0) ah = h;
    int mxh = res_med(&e->max_a, -1, e);
    if (mxh >= 0) { if (!e->caixa_borda) mxh += extra_v(n); if (ah > mxh) ah = mxh; }
    int mnh = res_med(&e->min_a, -1, e);
    if (e->min_a.u == U_VH || e->min_a.u == U_PX) { if (mnh > 0) { if (!e->caixa_borda) mnh += extra_v(n); if (ah < mnh) ah = mnh; } }
    if (ah < extra_v(n)) ah = extra_v(n);
    n->a = ah;
    n->l = w;
    return ah;
}

/* ================================================================ achatar */

/* camadas dentro de um contexto (Apêndice E): fundo do próprio, z negativos,
 * fundos de bloco, floats, conteúdo inline, posicionados z auto/0, z positivos */
#define B_FUNDO 0
#define B_BLOCO 120
#define B_FLOAT 124
#define B_INLINE 128
#define B_POS 130
#define B_FIM 0xFFFF
static uint16_t b_de_z(int z) { if (z < 0) return (uint16_t)(z < -99 ? 1 : 100 + z); if (z == 0) return B_POS; return (uint16_t)(B_POS + (z > 65000 ? 65000 : z)); }
static ctx_m ctx_raiz = { NULL, 0, 0, 0, 1 };
static ctx_m *ctx_cur = &ctx_raiz, *ctx_real = &ctx_raiz; static uint16_t b_cur = B_INLINE; static int seq_cur, cam_cur;
static ctx_m *ctx_novo(ctx_m *pai, uint16_t b, int real)
{
    ctx_m *c = m_novo(mo, sizeof(ctx_m));
    if (!c) return pai;
    c->pai = pai; c->b = b; c->seq = seq_cur++; c->prof = pai->prof + 1; c->real = (uint8_t)real;
    return c;
}
static void cmd_novo(cmd_t *c)
{
    c->ctx = ctx_cur; c->b = b_cur; c->seq = seq_cur++; c->cam = cam_cur;
    if (!crescer_v(mo, (void **)&mo->cmds, &mo->cap_cmds, mo->n_cmds + 1, sizeof(cmd_t))) return;
    c->cx0 = mo->clip[0]; c->cy0 = mo->clip[1]; c->cx1 = mo->clip[2]; c->cy1 = mo->clip[3];
    mo->cmds[mo->n_cmds++] = *c;
}
static void regiao(int x, int y, int l, int a, int alvo)
{
    if (alvo < 0 || l <= 0 || a <= 0) return;
    if (!crescer_v(mo, (void **)&mo->regs, &mo->cap_regs, mo->n_regs + 1, sizeof(regiao_t))) return;
    regiao_t *r = &mo->regs[mo->n_regs++];
    r->ctx = ctx_cur; r->b = b_cur; r->seq = seq_cur++; r->cam = cam_cur;
    r->x = x; r->y = y; r->l = l; r->a = a; r->alvo = alvo;
    memcpy(r->cl, mo->clip, sizeof r->cl);
}

/* texto_cmd: o nó "no" é o dono do estilo (o texto pode ser de um nó
 * dentro do bloco; a animação muda a cor dele). */
static void texto_cmd(no_m *no, int x, int y, int l, int a, const char *t, int nt, const estilo_t *e, uint32_t cor)
{
    cmd_t c; memset(&c, 0, sizeof c);
    c.tipo = C_TEXTO; c.x = x; c.y = y; c.l = l; c.a = a; c.t = t; c.nt = nt;
    c.tam = e->tam; c.cor = cor; c.peso = e->peso; c.italico = e->italico; c.ls64 = e->ls64;
    c.sublinha = (uint8_t)(e->sublinha | (e->risca << 1));
    c.raio = e->maiusc;
    c.fo = fonte_de(e);
    c.no = no; c.fonte = 3;
    c.fil = filtro_atual;
    if (e->tam <= 0) return;      /* font-size: 0: o texto ocupa (o espaçamento) mas não se vê */
    if (e->tem_cor_deco) c.bc[0] = e->cor_deco | 0xFF000000u;     /* a cor do sublinhado (texto_ttf) */
    if (e->sombra_txt) {          /* text-shadow (D271): a primeira sombra, "dx dy [desfoque] cor", sem desfocar */
        const char *p[5]; int tp[5];
        int fim = 0, prof = 0;
        while (e->sombra_txt[fim] && (prof || e->sombra_txt[fim] != ',')) { if (e->sombra_txt[fim] == '(') prof++; else if (e->sombra_txt[fim] == ')') prof--; fim++; }
        int np = palavras(e->sombra_txt, fim, p, tp, 5), v[3] = { 0, 0, 0 }, nvl = 0;
        uint32_t cs = 0xFF000000u | cor;
        for (int i = 0; i < np; i++) {
            medida_t md; uint32_t cc;
            if (nvl < 3 && ler_medida_m(p[i], tp[i], &md) && (md.u == U_PX || md.u == U_EM || md.u == U_REM)) v[nvl++] = px_de(&md, e->tam);
            else if (ler_cor(p[i], tp[i], &cc, cor)) cs = cc;
        }
        if (nvl >= 2 && (cs >> 24) && (v[0] || v[1])) {
            cmd_t s = c;
            s.x += v[0]; s.y += v[1]; s.cor = cs & 0xFFFFFF; s.sublinha = 0; s.fonte = 0; s.no = NULL;
            if (!s.fil.ativo && ((cs >> 24) < 250 || v[2] > 2)) {    /* translúcida ou difusa: mais clara */
                unsigned al = (cs >> 24) * (v[2] > 2 ? 150u : 255u) / 255u;
                memset(&s.fil, 0, sizeof s.fil); s.fil.ativo = 1; s.fil.tem_opac = 1; s.fil.opac = (uint8_t)al; s.fil.brilho = 100;
            }
            cmd_novo(&s);
        }
    }
    cmd_novo(&c);
}

static int alvo_form(no_m *n, int tipo)
{
    no_m *f = n->pai;
    while (f && !igual(f->tag, "form")) f = f->pai;
    if (!crescer_v(mo, (void **)&mo->alvos, &mo->cap_alvos, mo->n_alvos + 1, sizeof(motor_alvo_t))) return -1;
    motor_alvo_t *a = &mo->alvos[mo->n_alvos];
    memset(a, 0, sizeof *a);
    a->tipo = tipo;
    a->no = n;
    /* o elemento do DOM: o clique chama o tratador, se o houver (D160) */
    a->dom = n->dom;
    const char *jsa = atributo_m(n, "data-sagui-js");
    a->js = jsa ? texto_para_int(jsa) : -1;
    const char *ca = atributo_m(n, "data-sagui-campo");
    a->campo = ca ? texto_para_int(ca) : -1;
    if (tipo == MA_BOTAO) {
        const char *ty = atributo_m(n, "type");
        /* sem formulário dono, botão nenhum envia (HTML: "form owner") */
        a->envia = f && (igual(n->tag, "button") ? (!ty || igual(ty, "submit")) : (ty && (igual(ty, "submit") || igual(ty, "image"))));
    }
    const char *ac = f ? atributo_m(f, "action") : NULL;
    char u[600];
    juntar(mo->url, ac && ac[0] ? ac : mo->url, u, sizeof u);
    a->href = m_dup(mo, u, (int)tam_texto(u));
    a->metodo = f ? atributo_m(f, "method") : NULL;
    const char *nm = atributo_m(n, "name");
    if (tipo == MA_BOTAO && f) {   /* o nome vem do primeiro campo de texto */
        nm = NULL;
        no_m *pilha[64]; int np = 0; no_m *q = f->filho;
        while ((q || np) && !nm) {
            if (!q) { q = pilha[--np]->prox; continue; }
            if (!q->texto && igual(q->tag, "input")) { const char *t = atributo_m(q, "type"); if (!t || igual(t, "text") || igual(t, "search")) nm = atributo_m(q, "name"); }
            if (!q->texto && igual(q->tag, "textarea")) nm = atributo_m(q, "name");
            if (!q->texto && q->filho && np < 64) { pilha[np++] = q; q = q->filho; continue; }
            q = q->prox;
        }
    }
    a->nome = nm ? nm : "q";
    /* escondidos */
    if (f) {
        char fx[600]; fx[0] = 0;
        no_m *pilha[64]; int np = 0; no_m *q = f->filho;
        while (q || np) {
            if (!q) { q = pilha[--np]->prox; continue; }
            if (!q->texto && igual(q->tag, "input")) {
                const char *t = atributo_m(q, "type"), *nn = atributo_m(q, "name"), *vv = atributo_m(q, "value");
                if (t && igual(t, "hidden") && nn && (int)(tam_texto(fx) + tam_texto(nn) + (vv ? tam_texto(vv) : 0)) < 560) {
                    if (fx[0]) junta_texto(fx, "&", sizeof fx);
                    junta_texto(fx, nn, sizeof fx); junta_texto(fx, "=", sizeof fx); if (vv) junta_texto(fx, vv, sizeof fx);
                }
            }
            if (!q->texto && q->filho && np < 64) { pilha[np++] = q; q = q->filho; continue; }
            q = q->prox;
        }
        a->fixos = m_dup(mo, fx, (int)tam_texto(fx));
    } else a->fixos = "";
    return mo->n_alvos++;
}


/* ================================================================ SVG: svg.c (renderizador completo, pelo Canvas 2D) */

typedef struct { no_m *n; int sx, sy; int clip[4]; int cb[4]; ctx_m *ctx, *real; int cam; } adiado_t;
static adiado_t adiados[512]; static int n_adiados;

static void achatar(no_m *n, int ox, int oy, int cb_x, int cb_y, int cb_l, int cb_a);
static void achatar_adiados(int ini, int fixo_vira_abs);

static void posicionar_abs(no_m *c, int cb_x, int cb_y, int cb_l, int cb_a, int static_x, int static_y)
{
    estilo_t *e = &c->e;
    int top = res_med(&e->pos[0], cb_a, e), dir = res_med(&e->pos[1], cb_l, e), bai = res_med(&e->pos[2], cb_a, e), esq = res_med(&e->pos[3], cb_l, e);
    if (e->pos[0].u == U_AUTO) top = -INF;
    if (e->pos[1].u == U_AUTO) dir = -INF;
    if (e->pos[2].u == U_AUTO) bai = -INF;
    if (e->pos[3].u == U_AUTO) esq = -INF;
    caixa_modelo(c, cb_l);
    int forca_l = -1;
    if (e->larg.u == U_AUTO && esq > -INF && dir > -INF) { forca_l = cb_l - esq - dir - c->ml - c->mr; if (forca_l < 0) forca_l = 0; }
    int forca_a = -1;
    bool alt_ajustada = igual(c->tag, "dialog");   /* el <dialog> lleva height:fit-content en el html.css de los navegadores (D680) */
    if (e->alt.u == U_AUTO && top > -INF && bai > -INF && !alt_ajustada) { forca_a = cb_a - top - bai - c->mt - c->mb; if (forca_a < 0) forca_a = -1; }
    layout_no(c, cb_l, forca_l, forca_a);
    int x, y;
    if (esq > -INF) x = cb_x + esq + c->ml;
    else if (dir > -INF) x = cb_x + cb_l - dir - c->l - c->mr;
    else x = static_x + c->ml;
    if (e->marg[3].u == U_AUTO && e->marg[1].u == U_AUTO && esq > -INF && dir > -INF) x = cb_x + esq + (cb_l - esq - dir - c->l) / 2;
    if (top > -INF) y = cb_y + top + c->mt;
    else if (bai > -INF) y = cb_y + cb_a - bai - c->a - c->mb;
    else y = static_y + c->mt;
    /* top y bottom fijos con margin-top y margin-bottom auto: centrado en vertical (CSS 2.1, 10.6.4; el diálogo modal) */
    if (e->marg[0].u == U_AUTO && e->marg[2].u == U_AUTO && top > -INF && bai > -INF) y = cb_y + top + (cb_a - top - bai - c->a) / 2;
    c->x = x; c->y = y;   /* absolutos: coordenadas da página */
}

static void achatar_filhos(no_m *n, int ox, int oy, int cb_x, int cb_y, int cb_l, int cb_a)
{
    for (no_m *c = n->filho; c; c = c->prox) {
        if (c->texto || c->e.display == D_NONE) continue;
        if (fora_do_fluxo(c)) {
            if (n_adiados < 512) {
                adiado_t *a = &adiados[n_adiados++];
                a->n = c;
                a->sx = ox + c->x; a->sy = oy + c->y;   /* posição estática */
                memcpy(a->clip, mo->clip, sizeof a->clip);
                if (c->e.position == P_FIXED) { a->clip[0] = -INF; a->clip[1] = -INF; a->clip[2] = INF; a->clip[3] = INF; }
                a->ctx = ctx_cur; a->real = ctx_real; a->cam = cam_cur;
                a->cb[0] = cb_x; a->cb[1] = cb_y; a->cb[2] = cb_l; a->cb[3] = cb_a;
            }
            continue;
        }
        achatar(c, ox, oy, cb_x, cb_y, cb_l, cb_a);
    }
}

/* ------------------------------------------------- gradientes */
typedef unsigned long long u64;
static int32_t seno_g(int g);
#define G_MAX 24
typedef struct grad_m {
    uint8_t radial, rep, circulo, n;
    int32_t dx, dy;            /* linear: direção (16.16) */
    int cx, cy, rx, ry;        /* radial: centro e raios (px, relativos à caixa) */
    int len;                   /* linear: comprimento da linha (px) */
    uint32_t cor[G_MAX];       /* ARGB */
    int pos[G_MAX];            /* 0..65536 ao longo da linha (pode passar) */
} grad_m;
static uint32_t isqrt64(u64 v) { u64 r = 0, b = (u64)1 << 62; while (b > v) b >>= 2; while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return (uint32_t)r; }
/* separa os argumentos de topo (vírgulas fora de parênteses) */
static int grad_args(const char *a, int n, const char **p, int *t, int max)
{
    int k = 0, prof = 0, ini = 0;
    for (int i = 0; i <= n && k < max; i++) {
        if (i < n && a[i] == '(') prof++;
        else if (i < n && a[i] == ')') prof--;
        if (i == n || (a[i] == ',' && !prof)) {
            int s = ini, f = i; while (s < f && eh_esp(a[s])) s++; while (f > s && eh_esp(a[f - 1])) f--;
            p[k] = a + s; t[k] = f - s; k++; ini = i + 1;
        }
    }
    return k;
}
static int grad_comp(const char *s, int n, int base, const estilo_t *e, int *ok)   /* comprimento -> px */
{
    medida_t md; *ok = 0;
    if (!ler_medida_m(s, n, &md) || md.u == U_AUTO || md.u == U_NONE) return 0;
    *ok = 1;
    if (md.u == U_PCT) return muldiv(md.v, base, 10000);
    if (md.u == U_EM || md.u == U_REM) return px_de(&md, e->tam);
    int r = res_med(&md, base, e);
    return r < 0 ? 0 : r;
}
static grad_m *grad_montar(const char *g, int l, int a, const estilo_t *e)
{
    grad_m *G = m_novo(mo, sizeof(grad_m));
    if (!G) return NULL;
    G->rep = igual_n(g, "repeating-", 10);
    if (G->rep) g += 10;
    G->radial = g[0] == 'r';
    const char *ab = acha_char(g, '(');
    if (!ab) return NULL;
    int n = (int)tam_texto(ab + 1) - 1;
    const char *p[G_MAX + 2]; int t[G_MAX + 2];
    int k = grad_args(ab + 1, n, p, t, G_MAX + 2);
    int ini = 0;
    uint32_t c;
    if (!G->radial) {
        /* direção: padrão "to bottom" */
        G->dx = 0; G->dy = 65536;
        if (k && !ler_cor(p[0], t[0], &c, e->cor)) {
            const char *d = p[0]; int dn = t[0];
            if (dn > 3 && igual_n(d, "to ", 3)) {
                int sx = 0, sy = 0;
                for (int i = 3; i < dn; i++) {
                    if (igual_n(d + i, "left", 4)) sx = -1; else if (igual_n(d + i, "right", 5)) sx = 1;
                    else if (igual_n(d + i, "top", 3)) sy = -1; else if (igual_n(d + i, "bottom", 6)) sy = 1;
                }
                if (sx && sy) {   /* canto: perpendicular à diagonal dos outros dois cantos */
                    u64 nn = (u64)a * a + (u64)l * l; uint32_t r = isqrt64(nn); if (!r) r = 1;
                    G->dx = sx * muldiv(a, 65536, (int)r); G->dy = sy * muldiv(l, 65536, (int)r);
                } else { G->dx = sx * 65536; G->dy = sy * 65536; }
            } else {
                int u; int v = num100(d, dn, &u); int cent;   /* centésimos de grau */
                const char *un = d + u;
                if (igual_n(un, "turn", 4)) cent = v * 360; else if (igual_n(un, "rad", 3)) cent = v * 5730 / 100; else if (igual_n(un, "grad", 4)) cent = v * 9 / 10; else cent = v;
                cent %= 36000; if (cent < 0) cent += 36000;
                int gi = cent / 100, gf = cent % 100;
                int32_t s0 = seno_g(gi), s1 = seno_g(gi + 1), c0 = seno_g(gi + 90), c1 = seno_g(gi + 91);
                G->dx = s0 + (s1 - s0) * gf / 100; G->dy = -(c0 + (c1 - c0) * gf / 100);
            }
            ini = 1;
        }
        int ax = G->dx < 0 ? -G->dx : G->dx, ay = G->dy < 0 ? -G->dy : G->dy;
        G->len = (int)(((int64_t)l * ax + (int64_t)a * ay) >> 16);
        if (G->len < 1) G->len = 1;
    } else {
        G->cx = l / 2; G->cy = a / 2;
        int tam = 3;   /* 0 closest-side 1 closest-corner 2 farthest-side 3 farthest-corner */
        int rx = -1, ry = -1;
        if (k && !ler_cor(p[0], t[0], &c, e->cor)) {
            const char *d = p[0]; int dn = t[0];
            const char *at = NULL;
            for (int i = 0; i + 1 < dn; i++) if (igual_n(d + i, "at ", 3) && (i == 0 || eh_esp(d[i - 1]))) { at = d + i + 3; break; }
            int fim_forma = at ? (int)(at - 3 - d) : dn;
            const char *w[4]; int tw[4]; int nw = palavras(d, fim_forma, w, tw, 4), nl = 0;
            for (int i = 0; i < nw; i++) {
                if (tw[i] == 6 && igual_n(w[i], "circle", 6)) G->circulo = 1;
                else if (igual_n(w[i], "closest-side", 12)) tam = 0;
                else if (igual_n(w[i], "closest-corner", 14)) tam = 1;
                else if (igual_n(w[i], "farthest-side", 13)) tam = 2;
                else if (igual_n(w[i], "farthest-corner", 15)) tam = 3;
                else { int ok; int v = grad_comp(w[i], tw[i], nl ? a : l, e, &ok); if (ok) { if (!nl) rx = v; else ry = v; nl++; } }
            }
            if (nl == 1) { G->circulo = 1; ry = rx; }
            if (at) {
                const char *q[2]; int tq[2]; int nq = palavras(at, dn - (int)(at - d), q, tq, 2);
                for (int i = 0; i < nq; i++) {
                    int eixo = i, ok, v = 0;
                    if (igual_n(q[i], "left", 4)) { eixo = 0; v = 0; ok = 1; } else if (igual_n(q[i], "right", 5)) { eixo = 0; v = l; ok = 1; }
                    else if (igual_n(q[i], "top", 3)) { eixo = 1; v = 0; ok = 1; } else if (igual_n(q[i], "bottom", 6)) { eixo = 1; v = a; ok = 1; }
                    else if (igual_n(q[i], "center", 6)) { v = eixo ? a / 2 : l / 2; ok = 1; }
                    else v = grad_comp(q[i], tq[i], eixo ? a : l, e, &ok);
                    if (ok) { if (eixo) G->cy = v; else G->cx = v; }
                }
            }
            ini = 1;
        }
        int fx = G->cx > l - G->cx ? G->cx : l - G->cx, fy = G->cy > a - G->cy ? G->cy : a - G->cy;
        int nx = G->cx < l - G->cx ? G->cx : l - G->cx, ny = G->cy < a - G->cy ? G->cy : a - G->cy;
        if (rx < 0) {
            if (G->circulo) {
                if (tam == 0) rx = nx < ny ? nx : ny;
                else if (tam == 2) rx = fx > fy ? fx : fy;
                else if (tam == 1) rx = (int)isqrt64((u64)nx * nx + (u64)ny * ny);
                else rx = (int)isqrt64((u64)fx * fx + (u64)fy * fy);
                ry = rx;
            } else {
                if (tam == 0 || tam == 1) { rx = nx; ry = ny; } else { rx = fx; ry = fy; }
                if (tam == 1 || tam == 3) {   /* passa pelo canto, mesma proporção do lado */
                    int cxk = tam == 1 ? nx : fx, cyk = tam == 1 ? ny : fy;
                    rx = rx * 141421 / 100000; ry = ry * 141421 / 100000;
                    if (cxk && cyk && rx && ry) {
                        /* fator exato: sqrt((cx/rx0)^2+(cy/ry0)^2) com rx0 = cxk, ry0 = cyk dá sqrt(2) */
                    }
                }
            }
        }
        G->rx = rx < 1 ? 1 : rx; G->ry = ry < 1 ? 1 : ry;
    }
    /* paradas: cor [pos [pos2]] */
    int base = G->radial ? G->rx : G->len;
    for (int i = ini; i < k && G->n < G_MAX; i++) {
        const char *w[3]; int tw[3]; int nw = 0;
        /* a cor pode ter espaços dentro de rgb(...): separa respeitando parênteses */
        const char *s0 = p[i]; int sn = t[i], j = 0;
        while (j < sn && nw < 3) {
            while (j < sn && eh_esp(s0[j])) j++;
            if (j >= sn) break;
            int a0 = j, prof = 0;
            while (j < sn && (prof || !eh_esp(s0[j]))) { if (s0[j] == '(') prof++; else if (s0[j] == ')') prof--; j++; }
            w[nw] = s0 + a0; tw[nw] = j - a0; nw++;
        }
        if (!nw || !ler_cor(w[0], tw[0], &c, e->cor)) continue;   /* (dica de transição sem cor: ignorada) */
        if (!(c >> 24)) c = 0;
        for (int z = 1; z <= (nw > 1 ? nw - 1 : 1) && G->n < G_MAX; z++) {
            int ok = 0, v = nw > z ? grad_comp(w[z], tw[z], base, e, &ok) : 0;
            G->cor[G->n] = c;
            G->pos[G->n] = ok ? muldiv(v, 65536, base ? base : 1) : -1;
            G->n++;
            if (nw <= 1) break;
        }
    }
    if (G->n < 1) return NULL;
    if (G->n == 1) { G->cor[1] = G->cor[0]; G->pos[1] = -1; G->n = 2; }
    /* posições: primeira 0, última 1, sem posição repartidas, nunca voltando */
    if (G->pos[0] < 0) G->pos[0] = 0;
    if (G->pos[G->n - 1] < 0) G->pos[G->n - 1] = 65536;
    for (int i = 1; i < G->n; i++) if (G->pos[i] >= 0 && G->pos[i] < G->pos[i - 1]) G->pos[i] = G->pos[i - 1];
    for (int i = 1; i < G->n; i++) {
        if (G->pos[i] >= 0) continue;
        int j = i; while (G->pos[j] < 0) j++;
        for (int z = i; z < j; z++) G->pos[z] = G->pos[i - 1] + (G->pos[j] - G->pos[i - 1]) * (z - i + 1) / (j - i + 1);
    }
    return G;
}
/* cor no ponto t (0..65536 ao longo da linha), interpolada com alfa pré-multiplicado */
static uint32_t grad_cor(const grad_m *G, int t)
{
    if (G->rep) {
        int a0 = G->pos[0], per = G->pos[G->n - 1] - a0;
        if (per > 0) { t = (t - a0) % per; if (t < 0) t += per; t += a0; }
    }
    if (t <= G->pos[0]) return G->cor[0];
    if (t >= G->pos[G->n - 1]) return G->cor[G->n - 1];
    int i = 1; while (i < G->n - 1 && t > G->pos[i]) i++;
    int a = G->pos[i - 1], b = G->pos[i];
    if (b <= a) return G->cor[i];
    uint32_t c0 = G->cor[i - 1], c1 = G->cor[i];
    int f = muldiv(t - a, 256, b - a);
    uint32_t A0 = c0 >> 24, A1 = c1 >> 24;
    uint32_t A = (A0 * (256 - (uint32_t)f) + A1 * (uint32_t)f) >> 8;
    uint32_t r = 0;
    for (int sh = 0; sh < 24; sh += 8) {
        uint32_t p0 = ((c0 >> sh) & 255) * A0, p1 = ((c1 >> sh) & 255) * A1;
        uint32_t pm = (p0 * (256 - (uint32_t)f) + p1 * (uint32_t)f) >> 8;
        r |= (A ? pm / A : 0) << sh;
    }
    return (A << 24) | r;
}

static void fundo_imagem(no_m *n, int x, int y);
/* box-shadow (D271): até 3 sombras "[inset] dx dy [desfoque [extensão]] cor". As de fora
 * pintam-se antes do fundo; as de dentro (inset), depois dele. O desfoque são até 6
 * anéis de opacidade crescente (só o contorno: a conta não depende da área da caixa). */
static void sombra_caixa(no_m *n, int x, int y, bool dentro)
{
    const estilo_t *e = &n->e;
    const char *s = e->sombra;
    const char *ini[3]; int tam[3]; int ns = 0;
    for (const char *a = s; *a && ns < 3;) {
        const char *b = a; int prof = 0;
        while (*b && (prof || *b != ',')) { if (*b == '(') prof++; else if (*b == ')') prof--; b++; }
        ini[ns] = a; tam[ns] = (int)(b - a); ns++;
        a = *b ? b + 1 : b;
    }
    for (int k = ns - 1; k >= 0; k--) {       /* a primeira da lista fica por cima */
        const char *p[6]; int t[6];
        int np = palavras(ini[k], tam[k], p, t, 6), v[4] = { 0, 0, 0, 0 }, nvl = 0;
        bool inset = false; uint32_t cor = 0xFF000000u | e->cor;
        for (int i = 0; i < np; i++) {
            medida_t md; uint32_t c;
            if (t[i] == 5 && igual_n(p[i], "inset", 5)) inset = true;
            else if (nvl < 4 && ler_medida_m(p[i], t[i], &md) && (md.u == U_PX || md.u == U_EM || md.u == U_REM)) v[nvl++] = px_de(&md, e->tam);
            else if (ler_cor(p[i], t[i], &c, e->cor)) cor = c;
        }
        if (nvl < 2 || inset != dentro || !(cor >> 24)) continue;
        int dx = v[0], dy = v[1], B = v[2] < 0 ? 0 : v[2] > 60 ? 60 : v[2], S = v[3];
        unsigned A = cor >> 24;
        int raio = e->raio > n->a / 2 ? n->a / 2 : e->raio;
        cmd_t c; memset(&c, 0, sizeof c);
        c.no = n; c.fil = filtro_atual;
        if (inset) {
            /* dentro da caixa do padding: uma moldura (mais larga do lado para onde a sombra cai) */
            int px0 = x + n->bl[3], py0 = y + n->bl[0], pl = n->l - n->bl[1] - n->bl[3], pa = n->a - n->bl[0] - n->bl[2];
            int passos = B ? (B < 4 ? B : 4) : 1;
            for (int q = 0; q < passos; q++) {
                int g = S + (B ? B * (passos - q) / passos - B / 2 : 0);
                int w[4] = { g + dy, g - dx, g - dy, g + dx };
                bool algo = false;
                for (int i = 0; i < 4; i++) { if (w[i] < 0) w[i] = 0; if (w[i] > (i & 1 ? pl : pa)) w[i] = i & 1 ? pl : pa; if (w[i]) algo = true; c.bw[i] = (int16_t)w[i]; c.bc[i] = ((A / (unsigned)passos) << 24) | (cor & 0xFFFFFF); }
                if (passos == 1) for (int i = 0; i < 4; i++) c.bc[i] = cor;
                if (!algo || pl <= 0 || pa <= 0) continue;
                c.tipo = C_BORDA; c.x = px0; c.y = py0; c.l = pl; c.a = pa; c.raio = (int16_t)(raio > n->bl[3] ? raio - n->bl[3] : 0);
                cmd_novo(&c);
            }
            continue;
        }
        bool opaco = (e->fundo >> 24) >= 250 && !e->mascara;     /* o fundo tapa o miolo da sombra */
        int passos = B ? (B < 6 ? B : 6) : 0;
        for (int q = 0; q < passos; q++) {       /* de fora para dentro: anéis cada vez mais opacos */
            int e0 = S + B / 2 - B * q / passos, e1 = S + B / 2 - B * (q + 1) / passos, g = e0 - e1;
            if (g <= 0 || n->l + 2 * e0 <= 0 || n->a + 2 * e0 <= 0) continue;
            if (!opaco && e1 < 0) continue;      /* fundo transparente: os anéis de dentro ver-se-iam através da caixa */
            c.tipo = C_BORDA; c.x = x + dx - e0; c.y = y + dy - e0; c.l = n->l + 2 * e0; c.a = n->a + 2 * e0;
            c.raio = (int16_t)(raio + e0 > 0 ? raio + e0 : 0);
            for (int i = 0; i < 4; i++) { c.bw[i] = (int16_t)g; c.bc[i] = ((A * (unsigned)(q + 1) / (unsigned)(passos + 1)) << 24) | (cor & 0xFFFFFF); }
            cmd_novo(&c);
        }
        int ei = B ? S - B / 2 : S;             /* o miolo: a sombra inteira */
        if (n->l + 2 * ei <= 0 || n->a + 2 * ei <= 0) continue;
        memset(c.bw, 0, sizeof c.bw);
        if (opaco) {
            c.tipo = C_RET; c.x = x + dx - ei; c.y = y + dy - ei; c.l = n->l + 2 * ei; c.a = n->a + 2 * ei; c.cor = cor;
            c.raio = (int16_t)(raio + ei > 0 ? raio + ei : 0);
            cmd_novo(&c);
        } else {                                /* fundo transparente: só o que sai da caixa (até quatro faixas) */
            int sx = x + dx - ei, sy = y + dy - ei, sl = n->l + 2 * ei, sa = n->a + 2 * ei;
            int my0 = sy > y ? sy : y, my1 = sy + sa < y + n->a ? sy + sa : y + n->a;
            int fx[4] = { sx, sx, sx, x + n->l > sx ? x + n->l : sx };
            int fy[4] = { sy, y + n->a > sy ? y + n->a : sy, my0, my0 };
            int fl[4] = { sl, sl, (x < sx + sl ? x : sx + sl) - sx, sx + sl - fx[3] };
            int fa[4] = { (y < sy + sa ? y : sy + sa) - sy, sy + sa - fy[1], my1 - my0, my1 - my0 };
            for (int i = 0; i < 4; i++) {
                if (fl[i] <= 0 || fa[i] <= 0) continue;
                c.tipo = C_RET; c.x = fx[i]; c.y = fy[i]; c.l = fl[i]; c.a = fa[i]; c.cor = cor; c.raio = 0;
                cmd_novo(&c);
            }
        }
    }
}

static void desenhar_caixa(no_m *n, int x, int y)
{
    estilo_t *e = &n->e;
    if (e->visivel || e->opaco0) return;
    if (e->sombra && n->l > 0 && n->a > 0) sombra_caixa(n, x, y, false);
    if (e->fundo && e->mascara && n->mask_img >= 0 && img_tem(&mo->imgs[n->mask_img]) && n->l > 0 && n->a > 0) {
        /* mask-image: a cor de fundo só onde a máscara é opaca (ajuste contain, centrada) */
        imagem_m *im = &mo->imgs[n->mask_img];
        cmd_t c; memset(&c, 0, sizeof c);
        c.tipo = C_MASK; c.img = n->mask_img; c.cor = e->fundo;
        int l = n->l, a = n->a;
        int il = img_nl(im), ia = img_na(im);
        if ((long long)il * n->a > (long long)ia * n->l) a = ia * n->l / (il ? il : 1); else l = il * n->a / (ia ? ia : 1);
        c.x = x + (n->l - l) / 2; c.y = y + (n->a - a) / 2; c.l = l; c.a = a;
        cmd_novo(&c);
    }
    if (e->fundo && !e->mascara) {
        cmd_t c; memset(&c, 0, sizeof c);
        c.tipo = C_RET; c.x = x; c.y = y; c.l = n->l; c.a = n->a; c.cor = e->fundo; c.raio = e->raio > n->a / 2 ? (int16_t)(n->a / 2) : e->raio;
        c.no = n; c.fonte = 1; c.fil = filtro_atual;
        cmd_novo(&c);
    }
    if (e->grad && !e->mascara && n->l > 0 && n->a > 0) {
        grad_m *G = grad_montar(e->grad, n->l, n->a, e);
        if (G) {
            cmd_t c; memset(&c, 0, sizeof c);
            c.tipo = C_GRAD; c.grad = G; c.x = x; c.y = y; c.l = n->l; c.a = n->a; c.raio = e->raio > n->a / 2 ? (int16_t)(n->a / 2) : e->raio;
            cmd_novo(&c);
        }
    }
    if (n->bg_img >= 0 && img_tem(&mo->imgs[n->bg_img]) && n->l > 0 && n->a > 0) fundo_imagem(n, x, y);
    if (e->sombra && n->l > 0 && n->a > 0) sombra_caixa(n, x, y, true);
    if (e->contorno > 0 && !e->contorno_sem && n->l > 0 && n->a > 0) {     /* outline: por fora da borda, sem ocupar espaço */
        int g = e->contorno, d = e->contorno_des + g;
        if (n->l + 2 * d > 0 && n->a + 2 * d > 0) {
            cmd_t c; memset(&c, 0, sizeof c);
            c.tipo = C_BORDA; c.x = x - d; c.y = y - d; c.l = n->l + 2 * d; c.a = n->a + 2 * d;
            for (int i = 0; i < 4; i++) { c.bw[i] = (int16_t)g; c.bc[i] = e->cor_contorno ? e->cor_contorno : 0xFF000000u | e->cor; }
            c.raio = (int16_t)(e->raio ? e->raio + d : 0);
            c.no = n; c.fil = filtro_atual;
            cmd_novo(&c);
        }
    }
    if (n->bl[0] || n->bl[1] || n->bl[2] || n->bl[3]) {
        cmd_t c; memset(&c, 0, sizeof c);
        c.tipo = C_BORDA; c.x = x; c.y = y; c.l = n->l; c.a = n->a;
        for (int i = 0; i < 4; i++) { c.bw[i] = (int16_t)n->bl[i]; c.bc[i] = e->cor_borda[i] ? e->cor_borda[i] : 0xFF000000u | e->cor; c.bst[i] = e->bst[i]; }
        c.raio = e->raio > n->a / 2 ? (int16_t)(n->a / 2) : e->raio;
        c.no = n; c.fonte = 2; c.fil = filtro_atual;
        cmd_novo(&c);
    }
}

/* ------------------------------------------------- imagem de fundo
 * CSS Backgrounds 3: área de posição = caixa do padding (background-origin
 * inicial), recorte = caixa da borda (background-clip inicial); tamanho,
 * posição (1 a 4 valores) e repetição por eixo. */
static int fundo_valor(const char *p, int t, int ref, const estilo_t *e, bool *ok)
{
    medida_t md;
    *ok = ler_medida_m(p, t, &md) && md.u != U_AUTO;
    if (!*ok) return 0;
    if (md.u == U_PCT) return muldiv(md.v, ref, 10000);
    if (md.u == U_VW) return muldiv(md.v, mo->vw, 10000);
    if (md.u == U_VH) return muldiv(md.v, mo->vh, 10000);
    return px_de(&md, e->tam);
}
static void fundo_tamanho(const estilo_t *e, int al, int aa, int il, int ia, int *l, int *a)
{
    *l = il; *a = ia;
    if (!e->bg_size) return;
    const char *p[2]; int t[2];
    int k = palavras(e->bg_size, (int)tam_texto(e->bg_size), p, t, 2);
    if (k >= 1 && (igual_n(p[0], "cover", 5) || igual_n(p[0], "contain", 7))) {
        bool cobre = igual_n(p[0], "cover", 5);
        /* escala única: a maior (cobre) ou a menor (contém) que encaixa um eixo */
        bool por_l = (int64_t)al * ia > (int64_t)aa * il;   /* área mais larga que a imagem */
        if (por_l == cobre) { *l = al; *a = muldiv(ia, al, il); } else { *a = aa; *l = muldiv(il, aa, ia); }
        return;
    }
    bool ok;
    int w = -1, h = -1;
    if (k >= 1) { int v = fundo_valor(p[0], t[0], al, e, &ok); if (ok) w = v; }
    if (k >= 2) { int v = fundo_valor(p[1], t[1], aa, e, &ok); if (ok) h = v; }
    if (w >= 0 && h >= 0) { *l = w; *a = h; }
    else if (w >= 0) { *l = w; *a = muldiv(ia, w, il); }
    else if (h >= 0) { *a = h; *l = muldiv(il, h, ia); }
}
/* Um eixo da posição: palavra-chave (0, 50 ou 100%) e deslocamento opcional. */
static int fundo_eixo(const char *kw, int kt, const char *off, int ot, int livre, const estilo_t *e)
{
    bool ok;
    int fim = kt > 0 && ((kt == 5 && igual_n(kw, "right", 5)) || (kt == 6 && igual_n(kw, "bottom", 6)));
    int base = !kt ? 0 : (kt == 6 && igual_n(kw, "center", 6)) ? livre / 2 : fim ? livre : 0;
    if (!kt) return fundo_valor(off, ot, livre, e, &ok);   /* só medida: % vale do espaço livre */
    if (ot) { int d = fundo_valor(off, ot, livre, e, &ok); if (ok) return fim ? livre - d : base + d; }
    return base;
}
static bool kw_y(const char *p, int t) { return (t == 3 && igual_n(p, "top", 3)) || (t == 6 && igual_n(p, "bottom", 6)); }
static bool kw_x(const char *p, int t) { return (t == 4 && igual_n(p, "left", 4)) || (t == 5 && igual_n(p, "right", 5)); }
static bool kw(const char *p, int t) { return kw_x(p, t) || kw_y(p, t) || (t == 6 && igual_n(p, "center", 6)); }
static void fundo_posicao(const estilo_t *e, int livre_x, int livre_y, int *ox, int *oy)
{
    *ox = *oy = 0;
    const char *p[4]; int t[4];
    int k = e->bg_pos ? palavras(e->bg_pos, (int)tam_texto(e->bg_pos), p, t, 4) : 0;
    /* eixo x e y: (palavra-chave, deslocamento) */
    const char *xk = NULL, *xo = NULL, *yk = NULL, *yo = NULL; int xkt = 0, xot = 0, ykt = 0, yot = 0;
    if (k == 1) {
        if (kw_y(p[0], t[0])) { yk = p[0]; ykt = t[0]; xk = "center"; xkt = 6; }
        else { if (kw(p[0], t[0])) { xk = p[0]; xkt = t[0]; } else { xo = p[0]; xot = t[0]; } yk = "center"; ykt = 6; }
    } else if (k == 2) {
        int a = 0, b = 1;
        if (kw_y(p[0], t[0]) || kw_x(p[1], t[1])) { a = 1; b = 0; }
        if (kw(p[a], t[a])) { xk = p[a]; xkt = t[a]; } else { xo = p[a]; xot = t[a]; }
        if (kw(p[b], t[b])) { yk = p[b]; ykt = t[b]; } else { yo = p[b]; yot = t[b]; }
    } else if (k >= 3) {
        /* palavra-chave seguida de deslocamento opcional, em qualquer ordem dos eixos */
        for (int i = 0; i < k; i++) {
            if (!kw(p[i], t[i])) continue;
            const char *o = NULL; int ot = 0;
            if (i + 1 < k && !kw(p[i + 1], t[i + 1])) { o = p[i + 1]; ot = t[i + 1]; }
            bool eixo_y = kw_y(p[i], t[i]) || (t[i] == 6 && igual_n(p[i], "center", 6) && xkt);
            if (eixo_y) { yk = p[i]; ykt = t[i]; yo = o; yot = ot; } else { xk = p[i]; xkt = t[i]; xo = o; xot = ot; }
        }
    }
    if (e->bg_px) { xk = NULL; xkt = 0; xo = NULL; xot = 0; const char *q[2]; int u[2]; int n = palavras(e->bg_px, (int)tam_texto(e->bg_px), q, u, 2);
        if (n >= 1 && kw(q[0], u[0])) { xk = q[0]; xkt = u[0]; if (n == 2) { xo = q[1]; xot = u[1]; } } else if (n >= 1) { xo = q[0]; xot = u[0]; } }
    if (e->bg_py) { yk = NULL; ykt = 0; yo = NULL; yot = 0; const char *q[2]; int u[2]; int n = palavras(e->bg_py, (int)tam_texto(e->bg_py), q, u, 2);
        if (n >= 1 && kw(q[0], u[0])) { yk = q[0]; ykt = u[0]; if (n == 2) { yo = q[1]; yot = u[1]; } } else if (n >= 1) { yo = q[0]; yot = u[0]; } }
    *ox = xkt || xot ? fundo_eixo(xk, xkt, xo, xot, livre_x, e) : 0;
    *oy = ykt || yot ? fundo_eixo(yk, ykt, yo, yot, livre_y, e) : 0;
}
static void svg_no_tamanho(imagem_m *im, int w, int h, uint32_t cor);
static void fundo_imagem(no_m *n, int x, int y)
{
    estilo_t *e = &n->e;
    imagem_m *im = &mo->imgs[n->bg_img];
    int px0 = x + n->bl[3], py0 = y + n->bl[0];
    int al = n->l - n->bl[3] - n->bl[1], aa = n->a - n->bl[0] - n->bl[2];
    if (al <= 0 || aa <= 0) { px0 = x; py0 = y; al = n->l; aa = n->a; }
    int l, a;
    fundo_tamanho(e, al, aa, img_nl(im), img_na(im), &l, &a);
    int rx = e->bg_rep & 3, ry = e->bg_rep >> 2 & 3;
    /* round: ajusta o tamanho para caber um número inteiro de vezes */
    if (rx == 3 && l > 0) { int q = (al + l / 2) / l; if (q < 1) q = 1; int nl = al / q; if (ry != 3 && e->bg_size == NULL) a = muldiv(a, nl, l); l = nl; }
    if (ry == 3 && a > 0) { int q = (aa + a / 2) / a; if (q < 1) q = 1; a = aa / q; }
    if (l <= 0 || a <= 0) return;
    svg_no_tamanho(im, l, a, 0xFF000000u | e->cor);   /* SVG de fundo: nítido no tamanho do ladrilho */
    int ox, oy;
    fundo_posicao(e, al - l, aa - a, &ox, &oy);
    int salvo[4]; memcpy(salvo, mo->clip, sizeof salvo);
    if (x > mo->clip[0]) mo->clip[0] = x;
    if (y > mo->clip[1]) mo->clip[1] = y;
    if (x + n->l < mo->clip[2]) mo->clip[2] = x + n->l;
    if (y + n->a < mo->clip[3]) mo->clip[3] = y + n->a;
    /* space: imagens inteiras, a sobra vira espaço entre elas (cada uma é um comando) */
    int nx = 1, ny = 1, gx = 0, gy = 0, sx0 = px0 + ox, sy0 = py0 + oy;
    if (rx == 2) { nx = al / l; if (nx >= 2) { gx = (al - nx * l) / (nx - 1); sx0 = px0; } else nx = 1; }
    if (ry == 2) { ny = aa / a; if (ny >= 2) { gy = (aa - ny * a) / (ny - 1); sy0 = py0; } else ny = 1; }
    if (nx > 64) nx = 64;
    if (ny > 64) ny = 64;
    for (int j = 0; j < ny; j++)
        for (int i = 0; i < nx; i++) {
            cmd_t c; memset(&c, 0, sizeof c);
            c.tipo = C_IMG; c.img = n->bg_img;
            c.x = sx0 + i * (l + gx); c.y = sy0 + j * (a + gy); c.l = l; c.a = a; c.raio = e->raio;
            c.peso = (uint8_t)((rx == 0 || rx == 3 ? 1 : 0) | (ry == 0 || ry == 3 ? 2 : 0));   /* ladrilha no eixo */
            cmd_novo(&c);
        }
    memcpy(mo->clip, salvo, sizeof salvo);
}

/* SVG de arquivo: vetores desenhados de novo no tamanho em que aparecem (nítido em qualquer escala) */
static void svg_no_tamanho(imagem_m *im, int w, int h, uint32_t cor)
{
    if (!im->svg || w <= 0 || h <= 0 || w > 4096 || h > 4096 || (long)w * h > 4096L * 2048) return;
    if (im->px && im->l == w && im->a == h) return;
    uint32_t *px = svg_rasterizar(im->svg, im->svg_n, w, h, cor);
    if (!px) return;
    if (im->px) libera(im->px);
    im->px = px; im->l = w; im->a = h; im->alfa = 1;
}

/* Busca "<symbol id=ID ...>...</symbol>" en el texto de los demás <svg> de la página: los sprites
 * (as.com: iconos con <use href="#svg-menu"> y los símbolos en otro <svg> oculto) viven fuera del icono.
 * Devuelve el trozo (sin copiar) o NULL. */
static const char *simbolo_externo(const no_m *excepto, const char *id, int nid, int *largo)
{
    for (no_m *q = mo->raiz; q; q = proximo_no(q)) {
        if (q == excepto || q->texto || !q->t || q->nt < 20 || !igual(q->tag, "svg")) continue;
        const char *t = q->t; int nt = q->nt;
        for (int i = 0; i + nid + 8 < nt; i++) {
            if (t[i] != 'i' || t[i + 1] != 'd' || t[i + 2] != '=' || (t[i + 3] != '"' && t[i + 3] != '\'')) continue;
            if (memcmp(t + i + 4, id, (size_t)nid) != 0 || t[i + 4 + nid] != t[i + 3]) continue;
            int ini = i;
            while (ini > 0 && t[ini] != '<') ini--;
            if (memcmp(t + ini, "<symbol", 7) != 0) continue;
            for (int j = i; j + 9 <= nt; j++)
                if (memcmp(t + j, "</symbol>", 9) == 0) { *largo = j + 9 - ini; return t + ini; }
        }
    }
    return NULL;
}
static void fundo_posicao(const estilo_t *e, int livre_x, int livre_y, int *ox, int *oy);
static void controle(no_m *n, int x, int y)
{
    estilo_t *e = &n->e;
    if (e->visivel || e->opaco0) return;   /* visibility:hidden se hereda: ni imagen, ni SVG, ni control (as.com: las banderas del menú) */
    int cx = x + n->bl[3] + n->pl[3], cy = y + n->bl[0] + n->pl[0];
    int cl = n->l - extra_h(n), ca = n->a - extra_v(n);
    if (igual(n->tag, "img")) {
        if (n->img >= 0 && img_tem(&mo->imgs[n->img])) {
            cmd_t c; memset(&c, 0, sizeof c);
            svg_no_tamanho(&mo->imgs[n->img], cl, ca, 0xFF000000u | e->cor);
            c.tipo = C_IMG; c.x = cx; c.y = cy; c.l = cl; c.a = ca; c.img = n->img; c.raio = e->raio;
            imagem_m *im = &mo->imgs[n->img];
            int il = img_nl(im), ia = img_na(im);
            if (e->encaixe && il > 0 && ia > 0 && cl > 0 && ca > 0) {     /* object-fit e object-position (D271) */
                int dl = il, da = ia;       /* none: o tamanho natural */
                bool larga = (int64_t)cl * ia > (int64_t)ca * il;   /* a caixa é mais larga que a imagem */
                int modo = e->encaixe;
                if (modo == 4) modo = (il <= cl && ia <= ca) ? 3 : 1;
                if (modo == 1 || modo == 2) { if (larga == (modo == 2)) { dl = cl; da = muldiv(ia, cl, il); } else { da = ca; dl = muldiv(il, ca, ia); } }
                estilo_t *tmp = m_novo(mo, sizeof(estilo_t));
                int ox = (cl - dl) / 2, oy = (ca - da) / 2;
                if (tmp && e->encaixe_pos) { *tmp = *e; tmp->bg_pos = e->encaixe_pos; fundo_posicao(tmp, cl - dl, ca - da, &ox, &oy); }
                int salvo[4]; memcpy(salvo, mo->clip, sizeof salvo);
                if (cx > mo->clip[0]) mo->clip[0] = cx;
                if (cy > mo->clip[1]) mo->clip[1] = cy;
                if (cx + cl < mo->clip[2]) mo->clip[2] = cx + cl;
                if (cy + ca < mo->clip[3]) mo->clip[3] = cy + ca;
                c.x = cx + ox; c.y = cy + oy; c.l = dl; c.a = da;
                if (dl != cl || da != ca) c.raio = 0;
                cmd_novo(&c);
                memcpy(mo->clip, salvo, sizeof salvo);
            } else
            cmd_novo(&c);
        } else {
            const char *alt = atributo_m(n, "alt");
            if (alt && alt[0] && cl > 8 && (int)tam_texto(alt) <= cl / larg_letra(e)) texto_cmd(n, cx, cy, cl, ca, alt, (int)tam_texto(alt) < cl / larg_letra(e) ? (int)tam_texto(alt) : cl / larg_letra(e), e, 0x6A737C);
        }
        if (n->alvo >= 0) {
            if (n->img >= 0 && mo->imgs[n->img].url && mo->alvos[n->alvo].tipo == MA_LINK)
                mo->alvos[n->alvo].imagem = mo->imgs[n->img].url;
            regiao(x, y, n->l, n->a, n->alvo);
        } else if (n->img >= 0 && mo->imgs[n->img].url && !igual(mo->imgs[n->img].url, "svg")) {
            int alvo = -1;
            if (crescer_v(mo, (void **)&mo->alvos, &mo->cap_alvos, mo->n_alvos + 1, sizeof(motor_alvo_t))) {
                alvo = mo->n_alvos++;
                memset(&mo->alvos[alvo], 0, sizeof mo->alvos[alvo]);
                mo->alvos[alvo].tipo = MA_IMAGEM;
                mo->alvos[alvo].href = mo->imgs[n->img].url;
                mo->alvos[alvo].js = -1;
                mo->alvos[alvo].campo = -1;
                mo->alvos[alvo].dom = -1;
            }
            regiao(x, y, n->l, n->a, alvo);
        }
        return;
    }
    if (igual(n->tag, "svg")) {
        if (!n->t || cl <= 0 || ca <= 0) return;
        if (n->img < 0 || mo->imgs[n->img].l != cl || mo->imgs[n->img].a != ca) {
            if (n->img < 0) { if (mo->n_imgs >= MAX_IMGS_M) return; n->img = mo->n_imgs++; mo->imgs[n->img].url = (char *)"svg"; mo->imgs[n->img].tentou = 1; mo->imgs[n->img].alfa = 1; }
            imagem_m *im = &mo->imgs[n->img];
            if (im->px) libera(im->px);
            /* o <svg> embutido volta a ser texto (atributos + conteúdo cru) para o renderizador */
            int tam = 8 + n->nt;
            /* <use href="#x"> hacia un <symbol> de otro <svg>: se copian (hasta 4, 6 KB cada uno) al final */
            const char *sim[4]; int sim_n[4], n_sim = 0;
            for (int i = 0; i + 8 < n->nt && n_sim < 4; i++) {
                if (n->t[i] != 'h' || memcmp(n->t + i, "href=", 5) != 0 || n->t[i + 6] != '#') continue;
                int ini = i + 7, fim = ini;
                while (fim < n->nt && n->t[fim] != n->t[i + 5] && fim - ini < 60) fim++;
                int largo = 0;
                const char *r = simbolo_externo(n, n->t + ini, fim - ini, &largo);
                if (r && largo > 0 && largo < 6144) { sim[n_sim] = r; sim_n[n_sim++] = largo; tam += largo; }
            }
            for (atr_t *a = n->atr; a; a = a->prox) tam += (int)tam_texto(a->nome) + (int)tam_texto(a->valor) + 4;
            char *xml = aloca((unsigned)tam + 16);
            im->px = NULL;
            if (xml) {
                /* fill/stroke do CSS da página entram como estilo do <svg> (antes do style próprio, que vale mais) */
                char css[200]; int kc = 0; css[0] = 0;
                if (e->svg_fill) kc += formatar_texto(css + kc, sizeof css - (size_t)kc, "fill:%s;", e->svg_fill);
                if (e->svg_stroke) kc += formatar_texto(css + kc, sizeof css - (size_t)kc, "stroke:%s;", e->svg_stroke);
                if (e->svg_sw) kc += formatar_texto(css + kc, sizeof css - (size_t)kc, "stroke-width:%s;", e->svg_sw);
                const char *st0 = atributo_m(n, "style");
                tam += kc + 16;
                xml = realoca(xml, (unsigned)tam + 16);
                if (!xml) { im->l = cl; im->a = ca; goto svg_fim; }
                int k = formatar_texto(xml, (size_t)tam + 16, "<svg style=\"%s%s\"", css, st0 ? st0 : "");
                for (atr_t *a = n->atr; a; a = a->prox) if (!igual(a->nome, "style")) k += formatar_texto(xml + k, (size_t)(tam + 16 - k), " %s=\"%s\"", a->nome, a->valor);
                xml[k++] = '>';
                memcpy(xml + k, n->t, (size_t)n->nt); k += n->nt;
                for (int q = 0; q < n_sim; q++) { memcpy(xml + k, sim[q], (size_t)sim_n[q]); k += sim_n[q]; }
                memcpy(xml + k, "</svg>", 6); k += 6;
                im->px = svg_rasterizar(xml, k, cl, ca, 0xFF000000u | e->cor);
                libera(xml);
            }
            im->l = cl; im->a = ca;
        svg_fim:;
        }
        cmd_t c; memset(&c, 0, sizeof c);
        c.tipo = C_IMG; c.x = cx; c.y = cy; c.l = cl; c.a = ca; c.img = n->img;
        cmd_novo(&c);
        regiao(x, y, n->l, n->a, n->alvo);
        return;
    }
    if (igual(n->tag, "video") || igual(n->tag, "iframe") || igual(n->tag, "embed") || igual(n->tag, "object") || igual(n->tag, "canvas")) {
        cmd_t c; memset(&c, 0, sizeof c);
        const char *tv = igual(n->tag, "canvas") || igual(n->tag, "iframe") ? atributo_m(n, "data-sagui-canvas") : NULL;
        if (tv && mo->g.tela) {   /* canvas com contexto 2D (ou iframe já pintado): pixels lidos na hora de pintar */
            if (igual(n->tag, "iframe")) alvo_link(n);
            c.tipo = C_TELA; c.x = cx; c.y = cy; c.l = cl; c.a = ca; c.img = texto_para_int(tv);
            cmd_novo(&c);
            if (igual(n->tag, "iframe")) regiao(cx, cy, cl, ca, n->alvo);   /* o quadro: coordenadas a partir do conteúdo */
            else regiao(x, y, n->l, n->a, n->alvo);
            return;
        }
        int vslot = igual(n->tag, "video") && mo->g.video ? video_slot(mo, n) : -1;   /* <video src> (D276) */
        if (igual(n->tag, "video") && (vslot >= 0 || (n->img >= 0 && img_tem(&mo->imgs[n->img])))) {     /* o póster (D271) */
            if (vslot >= 0 && !(n->img >= 0 && img_tem(&mo->imgs[n->img])) && !e->fundo && !e->grad && n->bg_img < 0) {   /* sin póster ni fondo del autor: negro */
                c.tipo = C_RET; c.x = cx; c.y = cy; c.l = cl; c.a = ca; c.cor = 0xFF000000;
                cmd_novo(&c);
            }
            if (n->img >= 0 && img_tem(&mo->imgs[n->img])) {
                c.tipo = C_IMG; c.x = cx; c.y = cy; c.l = cl; c.a = ca; c.img = n->img;
                cmd_novo(&c);
            }
            if (vslot >= 0) {   /* el cuadro se pinta encima, ajustado a la caja (C_TELA con peso = 'V') */
                cmd_t cv; memset(&cv, 0, sizeof cv);
                cv.tipo = C_TELA; cv.x = cx; cv.y = cy; cv.l = cl; cv.a = ca; cv.img = vslot; cv.peso = 'V';
                cv.cor = (atributo_m(n, "autoplay") ? VIDEO_AUTOPLAY : 0) | (atributo_m(n, "loop") ? VIDEO_LOOP : 0)
                       | (atributo_m(n, "muted") ? VIDEO_MUTED : 0) | (atributo_m(n, "controls") ? VIDEO_CONTROLS : 0);   /* las banderas viajan en cor */
                cmd_novo(&cv);
            }
            regiao(x, y, n->l, n->a, n->alvo);
            return;
        }
        /* o marcador escuro com o rótulo só quando o autor não deu fundo à caixa */
        bool marcador = !igual(n->tag, "canvas") && !e->fundo && !e->grad && n->bg_img < 0;
        c.tipo = C_RET; c.x = cx; c.y = cy; c.l = cl; c.a = ca; c.cor = marcador ? 0xFF202428 : 0;
        if (c.cor) cmd_novo(&c);
        if (marcador && cl >= 60 && ca >= 24) {
            const char *rot = igual(n->tag, "video") ? "[ video ]" : "[ quadro ]";
            texto_cmd(n, cx + 8, cy + 8, cl, 16, rot, (int)tam_texto(rot), e, 0xC4CBD2);
        }
        regiao(x, y, n->l, n->a, n->alvo);
        return;
    }
    if (igual(n->tag, "audio")) {       /* una barra; con src el navegador la anima con los controles (D489) */
        int aslot = mo->g.video ? video_slot(mo, n) : -1;
        if (!e->fundo && !e->grad && n->bg_img < 0) {
            cmd_t c; memset(&c, 0, sizeof c);
            c.tipo = C_RET; c.x = cx; c.y = cy; c.l = cl; c.a = ca; c.cor = 0xFFE9ECEF; c.raio = (int16_t)(ca / 2 < 27 ? ca / 2 : 27);
            cmd_novo(&c);
            if (aslot < 0 && cl >= 60 && ca >= 20) texto_cmd(n, cx + 16, cy + (ca - 16) / 2, cl, 16, "[ audio ]", 9, e, 0x202428);
        }
        if (aslot >= 0) {
            cmd_t cv; memset(&cv, 0, sizeof cv);
            cv.tipo = C_TELA; cv.x = cx; cv.y = cy; cv.l = cl; cv.a = ca; cv.img = aslot; cv.peso = 'V';
            cv.cor = VIDEO_AUDIO | (atributo_m(n, "autoplay") ? VIDEO_AUTOPLAY : 0) | (atributo_m(n, "loop") ? VIDEO_LOOP : 0)
                   | (atributo_m(n, "muted") ? VIDEO_MUTED : 0) | (atributo_m(n, "controls") ? VIDEO_CONTROLS : 0);
            cmd_novo(&cv);
        }
        regiao(x, y, n->l, n->a, n->alvo);
        return;
    }
    if (igual(n->tag, "input") || igual(n->tag, "select") || igual(n->tag, "textarea")) {
        const char *t = atributo_m(n, "type");
        const char *txt = NULL;
        int tipo_alvo = MA_CAMPO;
        if (igual(n->tag, "input")) {
            if (t && (igual(t, "checkbox") || igual(t, "radio"))) {
                if (atributo_m(n, "checked")) { cmd_t c; memset(&c, 0, sizeof c); c.tipo = C_RET; c.x = cx + 3; c.y = cy + 3; c.l = cl - 6; c.a = ca - 6; c.cor = 0xFF0B7A3E; c.raio = igual(t, "radio") ? (cl - 6) / 2 : 0; cmd_novo(&c); }
                return;
            }
            if (t && (igual(t, "submit") || igual(t, "button") || igual(t, "reset") || igual(t, "image"))) { txt = atributo_m(n, "value"); if (!txt) txt = "Enviar"; tipo_alvo = MA_BOTAO; }
            else { txt = atributo_m(n, "value"); if (!txt || !txt[0]) txt = n == mo->foco ? "" : atributo_m(n, "placeholder"); }
        } else if (igual(n->tag, "select")) {
            no_m *o = NULL;
            for (no_m *q = n->filho; q; q = q->prox) if (!q->texto && igual(q->tag, "option")) { if (!o || atributo_m(q, "selected")) o = q; }
            if (o && o->filho && o->filho->texto) txt = o->filho->t;
            tipo_alvo = 0;
            /* seta: um "v" de 8 x 4 px no espaço reservado à direita */
            int sx = cx + cl - SELECT_SETA + 6, sy = cy + ca / 2 - 2;
            for (int k = 0; k < 4; k++) {
                cmd_t c; memset(&c, 0, sizeof c);
                c.tipo = C_RET; c.x = sx + k; c.y = sy + k; c.l = 8 - 2 * k; c.a = 1; c.cor = 0xFF000000u | e->cor;
                if (c.l > 0) { cmd_t c2 = c; c2.l = 2; cmd_novo(&c2); c2.x = sx + 8 - k - 2; cmd_novo(&c2); }
            }
            cl -= SELECT_SETA;
        } else if (n == mo->foco) txt = atributo_m(n, "value");
        else if (n->filho && n->filho->texto) txt = n->filho->t;
        if (!txt && n == mo->foco) txt = "";
        if (txt) {
            int nt = (int)tam_texto(txt);
            if (n != mo->foco) while (nt && eh_esp(*txt)) { txt++; nt--; }
            for (const char *p = txt; p < txt + nt; p++) if (*p == '\n') { nt = (int)(p - txt); break; }
            int w = larg_texto(e, txt, nt);
            if (n == mo->foco) {   /* com foco, o fim do texto (onde se digita) fica à vista */
                while (nt && w > cl - 2) { int k = 1; while (k < nt && ((uint8_t)txt[k] & 0xC0) == 0x80) k++; txt += k; nt -= k; w = larg_texto(e, txt, nt); }
            } else {
                while (nt && w > cl) { do nt--; while (nt && ((uint8_t)txt[nt] & 0xC0) == 0x80); w = larg_texto(e, txt, nt); }
            }
            int tx = tipo_alvo == MA_BOTAO ? cx + (cl - w) / 2 : cx;
            const char *val = atributo_m(n, "value");
            uint32_t cor = (igual(n->tag, "input") && (!val || !val[0]) && tipo_alvo == MA_CAMPO) ? 0x757575 : e->cor;
            int ty = igual(n->tag, "textarea") ? cy : cy + (ca - altura_linha(e)) / 2 + (altura_linha(e) - e->tam) / 2;
            if (nt) texto_cmd(n, tx, ty, w, e->tam, txt, nt, e, cor);
            if (n == mo->foco) {   /* cursor de texto */
                cmd_t c; memset(&c, 0, sizeof c);
                c.tipo = C_RET; c.x = tx + w; c.y = ty - 1; c.l = 1; c.a = e->tam + 3; c.cor = 0xFF000000 | (e->cor & 0xFFFFFF);
                cmd_novo(&c);
            }
        }
        if (tipo_alvo && !atributo_m(n, "disabled")) regiao(x, y, n->l, n->a, alvo_form(n, tipo_alvo));
        return;
    }
}

/* ------------------------------------------------- transform */

static const int32_t SEN[91] = { 0,1144,2287,3430,4572,5712,6850,7987,9121,10252,11380,12505,13626,14742,15855,16962,18064,19161,20252,21336,
    22415,23486,24550,25607,26656,27697,28729,29753,30767,31772,32768,33754,34729,35693,36647,37590,38521,39441,40348,41243,42126,42995,43852,
    44695,45525,46341,47143,47930,48703,49461,50203,50931,51643,52339,53020,53684,54332,54963,55578,56175,56756,57319,57865,58393,58903,59396,
    59870,60326,60764,61183,61584,61966,62328,62672,62997,63303,63589,63856,64104,64332,64540,64729,64898,65048,65177,65287,65376,65446,65496,
    65526,65536 };   /* sen(g graus) x 65536 */
static int32_t seno_g(int g)
{
    g %= 360; if (g < 0) g += 360;
    if (g <= 90) return SEN[g];
    if (g <= 180) return SEN[180 - g];
    if (g <= 270) return -SEN[g - 180];
    return -SEN[360 - g];
}
static int32_t tan_g(int g) { int32_t c = seno_g(g + 90); return c ? muldiv(seno_g(g), 65536, c) : 0; }
/* ângulo em graus inteiros: deg, rad, turn, grad */
static int ler_angulo(const char *s, int n)
{
    int u; int v = num100(s, n, &u);
    if (!u) return 0;
    const char *un = s + u;
    if (igual_n(un, "rad", 3)) return v * 573 / 1000;
    if (igual_n(un, "turn", 4)) return v * 36 / 10;
    if (igual_n(un, "grad", 4)) return v * 9 / 1000;
    return v / 100;
}
static int32_t fator16(const char *s, int n)   /* número -> 16.16 */
{
    int u; int v = num100(s, n, &u);
    if (!u) return 65536;
    if (n > u && s[u] == '%') v /= 100;
    if (v > 3000) v = 3000; if (v < -3000) v = -3000;
    return v * 16384 / 25;
}
/* Matriz afim do transform: a b c d em 16.16, e f em px. Falso se identidade. */
static bool tf_matriz(const char *v, int l, int al, const estilo_t *es, int32_t M[6])
{
    M[0] = 65536; M[1] = 0; M[2] = 0; M[3] = 65536; M[4] = 0; M[5] = 0;
    bool algo = false;
    for (const char *p = v; *p;) {
        while (*p && (eh_esp(*p) || *p == ',')) p++;
        const char *nm = p; while (*p && *p != '(') p++;
        if (!*p) break;
        int nn = (int)(p - nm);
        const char *a0 = ++p; while (*p && *p != ')') p++;
        const char *a1 = p; if (*p) p++;
        const char *ar[6]; int an[6], na = 0;
        for (const char *q = a0; q < a1 && na < 6;) {
            while (q < a1 && (eh_esp(*q) || *q == ',')) q++;
            if (q >= a1) break;
            const char *w = q; while (q < a1 && !eh_esp(*q) && *q != ',') q++;
            ar[na] = w; an[na++] = (int)(q - w);
        }
        int32_t F[6] = { 65536, 0, 0, 65536, 0, 0 };
        #define NOME(t) (nn == (int)sizeof(t) - 1 && igual_n(nm, t, nn))
        if (NOME("translate") || NOME("translateX") || NOME("translateY") || NOME("translate3d")) {
            for (int k = 0; k < na && k < 2; k++) {
                medida_t md;
                if (!ler_medida_m(ar[k], an[k], &md)) continue;
                int eixo = NOME("translateY") ? 1 : k;
                if (NOME("translateX") && k) break;
                int px = md.u == U_PCT ? muldiv(md.v, eixo ? al : l, 10000) : md.u == U_EM || md.u == U_REM ? px_de(&md, es->tam) : res_med(&md, 0, es);
                if (md.u == U_PX) px = md.v;
                F[4 + eixo] = px;
                if (NOME("translateY")) break;
            }
        } else if (NOME("scale") || NOME("scaleX") || NOME("scaleY") || NOME("scale3d")) {
            int32_t sx = na ? fator16(ar[0], an[0]) : 65536, sy = na > 1 && !NOME("scale3d") ? fator16(ar[1], an[1]) : NOME("scale3d") && na > 1 ? fator16(ar[1], an[1]) : sx;
            if (NOME("scaleX")) sy = 65536;
            if (NOME("scaleY")) { sy = sx; sx = 65536; }
            F[0] = sx; F[3] = sy;
        } else if (NOME("rotate") || NOME("rotateZ")) {
            int g = na ? ler_angulo(ar[0], an[0]) : 0;
            int32_t sn = seno_g(g), cs = seno_g(g + 90);
            F[0] = cs; F[1] = sn; F[2] = -sn; F[3] = cs;
        } else if (NOME("skew") || NOME("skewX") || NOME("skewY")) {
            int gx = na ? ler_angulo(ar[0], an[0]) : 0, gy = na > 1 ? ler_angulo(ar[1], an[1]) : 0;
            if (NOME("skewY")) { gy = gx; gx = 0; }
            F[2] = tan_g(gx); F[1] = tan_g(gy);
        } else if (NOME("matrix") && na == 6) {
            for (int k = 0; k < 4; k++) F[k] = fator16(ar[k], an[k]);
            int u; F[4] = num100(ar[4], an[4], &u) / 100; F[5] = num100(ar[5], an[5], &u) / 100;
        } else continue;
        #undef NOME
        int32_t R[6];
        R[0] = (int32_t)(((int64_t)M[0] * F[0] + (int64_t)M[2] * F[1]) >> 16);
        R[1] = (int32_t)(((int64_t)M[1] * F[0] + (int64_t)M[3] * F[1]) >> 16);
        R[2] = (int32_t)(((int64_t)M[0] * F[2] + (int64_t)M[2] * F[3]) >> 16);
        R[3] = (int32_t)(((int64_t)M[1] * F[2] + (int64_t)M[3] * F[3]) >> 16);
        R[4] = (int32_t)(((int64_t)M[0] * F[4] + (int64_t)M[2] * F[5]) >> 16) + M[4];
        R[5] = (int32_t)(((int64_t)M[1] * F[4] + (int64_t)M[3] * F[5]) >> 16) + M[5];
        memcpy(M, R, sizeof R);
        algo = true;
    }
    return algo;
}
/* ponto (x, y) da página pela matriz em torno da origem (ox, oy); saída em 1/16 px */
static void tf_ponto(const int32_t M[6], int ox, int oy, int x, int y, int *rx, int *ry)
{
    int dx = x - ox, dy = y - oy;
    *rx = (int)((((int64_t)M[0] * dx + (int64_t)M[2] * dy) >> 12) + (ox + M[4]) * 16);
    *ry = (int)((((int64_t)M[1] * dx + (int64_t)M[3] * dy) >> 12) + (oy + M[5]) * 16);
}
static void tf_caixa(const int32_t M[6], int ox, int oy, int x, int y, int l, int a, int *bx, int *by, int *bl, int *ba)
{
    int px[4], py[4];
    tf_ponto(M, ox, oy, x, y, &px[0], &py[0]); tf_ponto(M, ox, oy, x + l, y, &px[1], &py[1]);
    tf_ponto(M, ox, oy, x + l, y + a, &px[2], &py[2]); tf_ponto(M, ox, oy, x, y + a, &px[3], &py[3]);
    int x0 = px[0], x1 = px[0], y0 = py[0], y1 = py[0];
    for (int i = 1; i < 4; i++) { if (px[i] < x0) x0 = px[i]; if (px[i] > x1) x1 = px[i]; if (py[i] < y0) y0 = py[i]; if (py[i] > y1) y1 = py[i]; }
    *bx = x0 >> 4; *by = y0 >> 4; *bl = ((x1 + 15) >> 4) - *bx; *ba = ((y1 + 15) >> 4) - *by;
}
static void tf_poly(cmd_t *c, const int32_t M[6], int ox, int oy, int x, int y, int l, int a, uint32_t cor)
{
    c->tipo = C_POLY; c->cor = cor;
    tf_ponto(M, ox, oy, x, y, &c->px4[0], &c->py4[0]); tf_ponto(M, ox, oy, x + l, y, &c->px4[1], &c->py4[1]);
    tf_ponto(M, ox, oy, x + l, y + a, &c->px4[2], &c->py4[2]); tf_ponto(M, ox, oy, x, y + a, &c->px4[3], &c->py4[3]);
    tf_caixa(M, ox, oy, x, y, l, a, &c->x, &c->y, &c->l, &c->a);
}
static int32_t abs32(int32_t v) { return v < 0 ? -v : v; }
/* aplica a matriz aos comandos [i0, n) e regiões [r0, n) já emitidos pela subárvore */
static void tf_aplicar(int i0, int r0, const int32_t M[6], int ox, int oy)
{
    bool alinhado = M[1] == 0 && M[2] == 0;
    int fim = mo->n_cmds;
    for (int i = i0; i < fim; i++) {
        cmd_t *c = &mo->cmds[i];
        if (c->cx0 > -INF / 2 && c->cx1 < INF / 2 && c->cy0 > -INF / 2 && c->cy1 < INF / 2) {
            int bx, by, bl, ba;
            tf_caixa(M, ox, oy, c->cx0, c->cy0, c->cx1 - c->cx0, c->cy1 - c->cy0, &bx, &by, &bl, &ba);
            c->cx0 = bx; c->cy0 = by; c->cx1 = bx + bl; c->cy1 = by + ba;
        }
        if (c->tipo == C_TEXTO && !alinhado) {
            /* texto girado: guarda o retângulo original e a inversa; a pintura rasteriza e amostra */
            int32_t det = (int32_t)(((int64_t)M[0] * M[3] - (int64_t)M[1] * M[2]) >> 16);
            if (!det) { c->tipo = C_NADA; continue; }
            c->q[0] = muldiv(M[3], 65536, det); c->q[1] = muldiv(-M[1], 65536, det); c->q[2] = muldiv(-M[2], 65536, det); c->q[3] = muldiv(M[0], 65536, det);
            c->q[4] = ox + M[4]; c->q[5] = oy + M[5];
            c->px4[0] = c->x; c->px4[1] = c->y; c->px4[2] = c->l; c->px4[3] = c->a;
            c->bw[0] = (int16_t)(ox - c->x); c->bw[1] = (int16_t)(oy - c->y);
            c->ol = c->l + c->tam; c->oa = c->a + c->tam / 2;   /* folga para itálico e descendentes */
            tf_caixa(M, ox, oy, c->x, c->y, c->ol, c->oa, &c->x, &c->y, &c->l, &c->a);
            c->tipo = C_TEXTOR;
            continue;
        }
        if ((alinhado && c->tipo != C_POLY && c->tipo != C_IMGR && c->tipo != C_TEXTOR) || c->tipo == C_TEXTO) {
            int bx, by, bl, ba;
            tf_caixa(M, ox, oy, c->x, c->y, c->l, c->a, &bx, &by, &bl, &ba);
            if (c->tipo == C_TEXTO) {
                int32_t esc = alinhado ? abs32(M[3]) : 65536;
                int t2 = (int)(((int64_t)c->tam * esc) >> 16);
                /* texto girado: fica reto, centrado no lugar novo */
                c->x = bx + (bl - (int)(((int64_t)c->l * (alinhado ? abs32(M[0]) : 65536)) >> 16)) / 2;
                c->y = by + (ba - (int)(((int64_t)c->a * esc) >> 16)) / 2;
                c->l = (int)(((int64_t)c->l * (alinhado ? abs32(M[0]) : 65536)) >> 16);
                c->a = (int)(((int64_t)c->a * esc) >> 16);
                c->tam = (int16_t)(t2 < 4 ? 4 : t2);
                continue;
            }
            c->x = bx; c->y = by; c->l = bl; c->a = ba;
            if (c->tipo == C_BORDA) {    /* espelhado (escala negativa, rotate(180deg)): os lados trocam de sítio (D271) */
                if (M[0] < 0) { int16_t w = c->bw[1]; c->bw[1] = c->bw[3]; c->bw[3] = w; uint32_t k = c->bc[1]; c->bc[1] = c->bc[3]; c->bc[3] = k; }
                if (M[3] < 0) { int16_t w = c->bw[0]; c->bw[0] = c->bw[2]; c->bw[2] = w; uint32_t k = c->bc[0]; c->bc[0] = c->bc[2]; c->bc[2] = k; }
            }
            if (c->tipo == C_RET || c->tipo == C_IMG || c->tipo == C_BORDA) c->raio = (int16_t)(((int64_t)c->raio * abs32(M[0])) >> 16);
            if (c->tipo == C_BORDA) for (int k = 0; k < 4; k++) c->bw[k] = (int16_t)((((int64_t)c->bw[k] * abs32(k & 1 ? M[0] : M[3])) >> 16) ? (((int64_t)c->bw[k] * abs32(k & 1 ? M[0] : M[3])) >> 16) : (c->bw[k] ? 1 : 0));
            continue;
        }
        /* girado ou inclinado */
        if (c->tipo == C_RET) { tf_poly(c, M, ox, oy, c->x, c->y, c->l, c->a, c->cor); continue; }
        if (c->tipo == C_BORDA) {
            cmd_t b = *c;
            c->tipo = C_NADA;
            int x = b.x, y = b.y, l = b.l, a = b.a;
            int lados[4][4] = { { x, y, l, b.bw[0] }, { x + l - b.bw[1], y, b.bw[1], a }, { x, y + a - b.bw[2], l, b.bw[2] }, { x, y, b.bw[3], a } };
            for (int k = 0; k < 4; k++) {
                if (!b.bw[k]) continue;
                cmd_t s2 = b;
                tf_poly(&s2, M, ox, oy, lados[k][0], lados[k][1], lados[k][2], lados[k][3], b.bc[k]);
                if (!crescer_v(mo, (void **)&mo->cmds, &mo->cap_cmds, mo->n_cmds + 1, sizeof(cmd_t))) break;
                c = &mo->cmds[i];
                mo->cmds[mo->n_cmds++] = s2;
            }
            continue;
        }
        if (c->tipo == C_IMG) {
            /* inversa: tela -> retângulo original */
            int32_t det = (int32_t)(((int64_t)M[0] * M[3] - (int64_t)M[1] * M[2]) >> 16);
            if (!det) { c->tipo = C_NADA; continue; }
            int x = c->x, y = c->y, l = c->l, a = c->a;
            int32_t ia = muldiv(M[3], 65536, det), ib = muldiv(-M[1], 65536, det), ic = muldiv(-M[2], 65536, det), id = muldiv(M[0], 65536, det);
            /* local = inv * (tela - (O + M.e) ) + (O - origem do retângulo) */
            c->q[0] = ia; c->q[1] = ib; c->q[2] = ic; c->q[3] = id;
            c->q[4] = ox + M[4]; c->q[5] = oy + M[5];
            c->ol = l; c->oa = a; c->bw[0] = (int16_t)(ox - x); c->bw[1] = (int16_t)(oy - y);
            tf_caixa(M, ox, oy, x, y, l, a, &c->x, &c->y, &c->l, &c->a);
            c->tipo = C_IMGR;
            continue;
        }
        if (c->tipo == C_POLY) {
            for (int k = 0; k < 4; k++) {
                int x16 = c->px4[k], y16 = c->py4[k];
                int dx = x16 - ox * 16, dy = y16 - oy * 16;
                c->px4[k] = (int)((((int64_t)M[0] * dx + (int64_t)M[2] * dy) >> 16) + (ox + M[4]) * 16);
                c->py4[k] = (int)((((int64_t)M[1] * dx + (int64_t)M[3] * dy) >> 16) + (oy + M[5]) * 16);
            }
            int x0 = c->px4[0], x1 = x0, y0 = c->py4[0], y1 = y0;
            for (int k = 1; k < 4; k++) { if (c->px4[k] < x0) x0 = c->px4[k]; if (c->px4[k] > x1) x1 = c->px4[k]; if (c->py4[k] < y0) y0 = c->py4[k]; if (c->py4[k] > y1) y1 = c->py4[k]; }
            c->x = x0 >> 4; c->y = y0 >> 4; c->l = ((x1 + 15) >> 4) - c->x; c->a = ((y1 + 15) >> 4) - c->y;
        }
    }
    for (int i = r0; i < mo->n_regs; i++) {
        regiao_t *r = &mo->regs[i];
        tf_caixa(M, ox, oy, r->x, r->y, r->l, r->a, &r->x, &r->y, &r->l, &r->a);
        r->cl[0] = r->cl[1] = -INF; r->cl[2] = r->cl[3] = INF;   /* con transformación, el recorte ya no es el mismo espacio */
    }
}

/* La extensión del contenido de n, relativa a la esquina de su caja de borde (D489): los hijos en el
 * flujo (sin entrar en los que ya recortan por su cuenta) y las líneas de texto. */
static void ext_rel(no_m *n, int ox, int oy, int *dir, int *baixo)
{
    for (no_m *c = n->filho; c; c = c->prox) {
        if (c->texto || c->e.display == D_NONE || fora_do_fluxo(c)) continue;
        int cx = ox + c->x, cy = oy + c->y;
        if (cx + c->l > *dir) *dir = cx + c->l;
        if (cy + c->a > *baixo) *baixo = cy + c->a;
        if (!c->e.corta) ext_rel(c, cx, cy, dir, baixo);
    }
    for (frag_t *f = n->frags; f; f = f->prox) {
        if (ox + f->x + f->l > *dir) *dir = ox + f->x + f->l;
        if (oy + f->y + f->a > *baixo) *baixo = oy + f->y + f->a;
    }
}

/* Calcula cuánto se puede desplazar el bloque y ajusta su desplazamiento (D489). */
static void rol_limites(no_m *n)
{
    estilo_t *e = &n->e;
    int pw = n->l - n->bl[1] - n->bl[3], ph = n->a - n->bl[0] - n->bl[2];
    n->rmax_x = n->rmax_y = 0;
    if ((e->ovx >= 2 || e->ovy >= 2 || n->rol_x || n->rol_y) && pw > 0 && ph > 0) {
        int dir = 0, baixo = 0;
        ext_rel(n, 0, 0, &dir, &baixo);
        int cw = dir - n->bl[3] + n->pl[1], ch = baixo - n->bl[0] + n->pl[2];
        if (e->ovx && cw > pw) n->rmax_x = cw - pw;
        if (e->ovy && ch > ph) n->rmax_y = ch - ph;
    }
    if (n->rol_x > n->rmax_x) n->rol_x = n->rmax_x;
    if (n->rol_y > n->rmax_y) n->rol_y = n->rmax_y;
    if (n->rol_x < 0) n->rol_x = 0;
    if (n->rol_y < 0) n->rol_y = 0;
}

static void barra_ret(int x, int y, int l, int a, uint32_t cor, int raio)
{
    if (l <= 0 || a <= 0) return;
    cmd_t c; memset(&c, 0, sizeof c);
    c.tipo = C_RET; c.x = x; c.y = y; c.l = l; c.a = a; c.cor = cor; c.raio = (int16_t)raio;
    cmd_novo(&c);
}

/* Pinta las barras de un bloque con overflow auto/scroll y lo anota para la rueda y el arrastre. */
static void barras_pintar(no_m *n, int x, int y)
{
    estilo_t *e = &n->e;
    int px = x + n->bl[3], py = y + n->bl[0], pw = n->l - n->bl[1] - n->bl[3], ph = n->a - n->bl[0] - n->bl[2];
    bool bv = e->ovy == 3 || (e->ovy == 2 && n->rmax_y > 0), bh = e->ovx == 3 || (e->ovx == 2 && n->rmax_x > 0);
    if ((!bv && !bh) || pw <= BARRA_L || ph <= BARRA_L) return;
    uint16_t bs = b_cur; b_cur = B_FIM;
    rolavel_t *r = mo->n_rols < ROL_MAX && !cam_cur ? &mo->rols[mo->n_rols++] : NULL;
    if (r) { memset(r, 0, sizeof *r); r->n = n; r->x = px; r->y = py; r->l = pw; r->a = ph; memcpy(r->cl, mo->clip, sizeof r->cl); r->tv0 = r->tv1 = r->th0 = r->th1 = -1; }
    if (bv) {
        int ta = ph - (bh ? BARRA_L : 0), tx = px + pw - BARRA_L;
        barra_ret(tx, py, BARRA_L, ta, 0xFFF1F1F1u, 0);
        int cont = ph + n->rmax_y, th = (int)((int64_t)ta * ph / (cont ? cont : 1));
        if (th < 20) th = 20;
        if (th > ta) th = ta;
        int ty = py + (n->rmax_y ? (int)((int64_t)(ta - th) * n->rol_y / n->rmax_y) : 0);
        barra_ret(tx + 2, ty + 1, BARRA_L - 4, th - 2, 0xFFA8A8A8u, 4);
        if (r) { r->bv = 1; r->tv0 = ty; r->tv1 = ty + th; }
    }
    if (bh) {
        int ta = pw - (bv ? BARRA_L : 0), ty = py + ph - BARRA_L;
        barra_ret(px, ty, ta, BARRA_L, 0xFFF1F1F1u, 0);
        int cont = pw + n->rmax_x, tw = (int)((int64_t)ta * pw / (cont ? cont : 1));
        if (tw < 20) tw = 20;
        if (tw > ta) tw = ta;
        int tx = px + (n->rmax_x ? (int)((int64_t)(ta - tw) * n->rol_x / n->rmax_x) : 0);
        barra_ret(tx + 1, ty + 2, tw - 2, BARRA_L - 4, 0xFFA8A8A8u, 4);
        if (r) { r->bh = 1; r->th0 = tx; r->th1 = tx + tw; }
    }
    if (bv && bh) barra_ret(px + pw - BARRA_L, py + ph - BARRA_L, BARRA_L, BARRA_L, 0xFFDCDCDCu, 0);
    b_cur = bs;
}

static void achatar_medir(no_m *n, int x, int y);
static void achatar(no_m *n, int ox, int oy, int cb_x, int cb_y, int cb_l, int cb_a)
{
    estilo_t *e = &n->e;
    if (e->display == D_NONE) return;
    int x = ox + n->x, y = oy + n->y;
    n->ax = x; n->ay = y; n->pintado = 1;
    if (e->opaco0) { achatar_medir(n, x, y); return; }
    /* o filtro do elemento: o próprio sobre o herdado (o texto de dentro
     * herda o filtro do contentor) */
    filtro_t fil_salvo = filtro_atual;
    filtro_mistura(&filtro_atual, &e->fil);
    ctx_m *ctx_salvo = ctx_cur, *real_salvo = ctx_real; uint16_t b_salvo = b_cur; int cam_salva = cam_cur;
    bool flex_pai = n->pai && (n->pai->e.display == D_FLEX || n->pai->e.display == D_IFLEX || n->pai->e.display == D_GRID);
    bool posic = e->position != P_STATIC, item_z = e->z_def && flex_pai;
    /* a animação pode mexer na opacidade: então o grupo de opacidade é preciso */
    anim_m *anim = e->an_nome ? anim_acha(mo, e->an_nome) : NULL;
    bool anim_opac = anim_tem_opac(anim);
    /* cria contexto: posicionado com z-index, item flex/grid com z-index, fixed/sticky, opacity < 1, transform */
    bool cria = ((posic || item_z) && e->z_def) || e->position == P_FIXED || e->position == P_STICKY || e->opac < 255 || e->tf_txt || anim_opac;
    if (cria) { ctx_cur = ctx_real = ctx_novo(ctx_real, b_de_z(e->z_def ? e->z : 0), 1); b_cur = B_FUNDO; }
    else if (posic) { ctx_cur = ctx_novo(ctx_real, B_POS, 0); b_cur = B_FUNDO; }
    else if (e->flutua) { ctx_cur = ctx_novo(ctx_cur, B_FLOAT, 0); b_cur = B_FUNDO; }
    /* inline-block, inline-flex, controles: pintados "como se criassem um contexto"
     * (CSS 2.1, apêndice E): fundo, blocos e texto de dentro ficam juntos, no
     * lugar do átomo na linha; os posicionados de dentro continuam no contexto real */
    /* itens de flex e grid pintam "exatamente como inline-blocks" (CSS Flexbox 1, 4.4; Grid 1, 9.5) */
    else if (eh_atomico(n) || flex_pai) { ctx_cur = ctx_novo(ctx_cur, B_INLINE, 0); b_cur = B_FUNDO; }
    else b_cur = (eh_bloco(e->display) || e->display == D_TABLE || e->display == D_FLEX || e->display == D_GRID || e->display == D_LIST) && !eh_atomico(n) ? B_BLOCO : B_INLINE;
    bool grupo = e->opac < 255 || anim_opac;
    if (grupo) { cmd_t g; memset(&g, 0, sizeof g); g.tipo = C_GRUPO; g.alfa = e->opac; g.x = -INF; g.y = -INF; g.l = 2 * INF; g.a = 2 * INF; g.no = n; cmd_novo(&g); }
    int32_t TM[6]; bool tem_tf = false;
    int tf_i0 = mo->n_cmds, tf_r0 = mo->n_regs;
    if (e->tf_txt && tf_matriz(e->tf_txt, n->l, n->a, e, TM)) {
        if (TM[0] == 65536 && TM[1] == 0 && TM[2] == 0 && TM[3] == 65536) { x += TM[4]; y += TM[5]; }   /* só desloca */
        else tem_tf = true;
    }
    if (e->position == P_STICKY && e->pos[0].u != U_AUTO && n->pai && mo->n_cams < 64) {
        no_m *p = n->pai;
        camada_t *k = &mo->cams[mo->n_cams++];
        k->fixo = 0; k->y0 = y; k->topo = res_med(&e->pos[0], cb_a, e);
        k->lim = (oy + p->a - p->bl[2] - p->pl[2]) - (y + n->a);
        if (k->lim < 0) k->lim = 0;
        cam_cur = mo->n_cams;
    }
    if (e->position == P_RELATIVE) {
        int t = res_med(&e->pos[0], cb_a, e), l = res_med(&e->pos[3], cb_l, e), b = res_med(&e->pos[2], cb_a, e), r = res_med(&e->pos[1], cb_l, e);
        if (t >= 0 || e->pos[0].u == U_PX) y += e->pos[0].u == U_AUTO ? 0 : t; else if (b > 0) y -= b;
        if (l >= 0 || e->pos[3].u == U_PX) x += e->pos[3].u == U_AUTO ? 0 : l; else if (r > 0) x -= r;
        if (e->pos[0].u == U_PX && e->pos[0].v < 0) y += 0;
    }
    if (e->display == D_CONTENTS) { achatar_filhos(n, x, y, cb_x, cb_y, cb_l, cb_a); ctx_cur = ctx_salvo; ctx_real = real_salvo; b_cur = b_salvo; cam_cur = cam_salva; filtro_atual = fil_salvo; return; }
    bool tem_caixa = !(e->display == D_INLINE && !eh_atomico(n));
    int salvo[4];
    memcpy(salvo, mo->clip, sizeof salvo);
    if (tem_caixa) {
        /* botão (ou outro átomo) cujo conteúdo é um link: a caixa inteira é clicável */
        if (n->alvo < 0 && !igual(n->tag, "a")) alvo_link(n);   /* data-sagui-js num bloco */
        if (n->alvo < 0 && eh_atomico(n))
            for (no_m *c = n->filho; c; c = c->prox) if (!c->texto && igual(c->tag, "a")) { int al = alvo_link(c); if (al >= 0) { n->alvo = al; break; } }
        desenhar_caixa(n, x, y);
        if (ctx_cur != ctx_salvo) b_cur = B_INLINE;   /* depois do fundo do contexto: o conteúdo dele */
        if (n->alvo >= 0 && (eh_atomico(n) || eh_bloco(e->display))) regiao(x, y, n->l, n->a, n->alvo);
        controle(n, x, y);
        /* <button>: o conteúdo é do autor; a caixa inteira é o botão */
        if (igual(n->tag, "button") && !atributo_m(n, "disabled")) regiao(x, y, n->l, n->a, alvo_form(n, MA_BOTAO));
        /* marcador de lista */
        if (e->display == D_LIST && e->lista && !e->visivel) {
            int lh = altura_linha(e);
            int my = y + n->bl[0] + n->pl[0] + (lh - e->tam) / 2;
            frag_t *pf = n->frags;
            while (pf && pf->nt < 0) pf = pf->prox;     /* as caixas em linha não são texto */
            if (pf) my = y + pf->y;
            if (e->lista == 1) {
                cmd_t c; memset(&c, 0, sizeof c);
                int r = e->tam / 5 + 1;
                c.tipo = C_RET; c.x = x - e->tam + 2; c.y = my + e->tam / 2 - r / 2 - 1; c.l = r; c.a = r; c.cor = 0xFF000000u | e->cor; c.raio = (int16_t)(r / 2);
                cmd_novo(&c);
            } else {
                int k = 1;
                for (no_m *q = n->ant; q; q = q->ant) if (!q->texto && q->e.display == D_LIST) k++;
                char num[12]; formatar_texto(num, sizeof num, "%d.", k);
                int nn = (int)tam_texto(num);
                char *p = m_dup(mo, num, nn);
                texto_cmd(n, x - nn * larg_letra(e) - 4, my, nn * larg_letra(e), e->tam, p, nn, e, e->cor);
            }
        }
        if (e->corta) {
            int c0 = x + n->bl[3], c1 = y + n->bl[0], c2 = x + n->l - n->bl[1], c3 = y + n->a - n->bl[2];
            if (c0 > mo->clip[0]) mo->clip[0] = c0;
            if (c1 > mo->clip[1]) mo->clip[1] = c1;
            if (c2 < mo->clip[2]) mo->clip[2] = c2;
            if (c3 < mo->clip[3]) mo->clip[3] = c3;
            rol_limites(n);
        }
    }
    int sx = x, sy = y;      /* el contenido, desplazado por la rueda o las barras (D489) */
    if (tem_caixa && e->corta) { sx -= n->rol_x; sy -= n->rol_y; }
    /* linhas de texto */
    for (frag_t *f = n->frags; f; f = f->prox) {
        no_m *tn = f->estilo_de;
        if (f->nt < 0) {     /* a caixa de um elemento em linha nesta linha (D271) */
            int pontas = -1 - f->nt, gl = tn->l, ga = tn->a, g1 = tn->bl[1], g3 = tn->bl[3];
            tn->l = f->l; tn->a = f->a;
            if (!(pontas & 1)) tn->bl[3] = 0;
            if (!(pontas & 2)) tn->bl[1] = 0;
            desenhar_caixa(tn, sx + f->x, sy + f->y);
            tn->l = gl; tn->a = ga; tn->bl[1] = g1; tn->bl[3] = g3;
            continue;
        }
        const estilo_t *te = tn->texto ? &tn->pai->e : &tn->e;
        uint32_t cor = te->cor;
        /* o filtro do texto: o da cadeia de antepassados até ao nó do texto */
        no_m *dono = tn->texto ? tn->pai : tn;
        filtro_t fil_texto, fil_guarda = filtro_atual;
        filtro_cadeia(dono, &fil_texto);
        filtro_atual = fil_texto;
        texto_cmd(dono, sx + f->x, sy + f->y, f->l, f->a, f->t, f->nt, te, cor);
        filtro_atual = fil_guarda;
        if (f->alvo >= 0) regiao(sx + f->x, sy + f->y - 2, f->l, f->a + 4, f->alvo);
    }
    int ncb_x = cb_x, ncb_y = cb_y, ncb_l = cb_l, ncb_a = cb_a;
    if (e->position != P_STATIC || e->tf_txt) { ncb_x = sx + n->bl[3]; ncb_y = sy + n->bl[0]; ncb_l = n->l - n->bl[1] - n->bl[3]; ncb_a = n->a - n->bl[0] - n->bl[2]; }
    int ad0 = n_adiados;
    achatar_filhos(n, sx, sy, ncb_x, ncb_y, ncb_l, ncb_a);
    if (tem_caixa && e->corta && (e->ovx >= 2 || e->ovy >= 2)) barras_pintar(n, x, y);
    if (e->tf_txt && n_adiados > ad0) {
        /* com transform, os posicionados de dentro (inclusive fixed) pertencem a este elemento e giram com ele */
        ctx_m *c1 = ctx_cur, *r1 = ctx_real; uint16_t b1 = b_cur; int k1 = cam_cur;
        achatar_adiados(ad0, 1);
        n_adiados = ad0;
        ctx_cur = c1; ctx_real = r1; b_cur = b1; cam_cur = k1;
    }
    memcpy(mo->clip, salvo, sizeof salvo);
    if (tem_tf) tf_aplicar(tf_i0, tf_r0, TM, x + n->l / 2, y + n->a / 2);
    /* o desfoque do elemento: desfoca a sua caixa depois de pintada */
    if (e->fil.ativo && e->fil.desf > 0 && n->l > 0 && n->a > 0) {
        cmd_t c; memset(&c, 0, sizeof c);
        c.tipo = C_BLUR; c.x = x; c.y = y; c.l = n->l; c.a = n->a; c.raio = e->fil.desf;
        cmd_novo(&c);
    }
    if (grupo) { uint16_t bs = b_cur; b_cur = B_FIM; cmd_t g; memset(&g, 0, sizeof g); g.tipo = C_GRUPO_FIM; g.alfa = e->opac; g.x = -INF; g.y = -INF; g.l = 2 * INF; g.a = 2 * INF; g.no = n; cmd_novo(&g); b_cur = bs; }
    ctx_cur = ctx_salvo; ctx_real = real_salvo; b_cur = b_salvo; cam_cur = cam_salva;
    filtro_atual = fil_salvo;
}

/* opacity:0: nada é pintado, mas as caixas existem (o JavaScript mede) */
static void achatar_medir(no_m *n, int x, int y)
{
    for (no_m *c = n->filho; c; c = c->prox) {
        if (c->texto || c->e.display == D_NONE) continue;
        c->ax = x + c->x; c->ay = y + c->y; c->pintado = 1;
        achatar_medir(c, c->ax, c->ay);
    }
}

/* fixo_vira_abs: dentro de um elemento com transform, fixed se posiciona nele (não na janela) */
static void achatar_adiados(int ini, int fixo_vira_abs)
{
    for (int i = ini; i < n_adiados; i++) {
        adiado_t a = adiados[i];
        no_m *c = a.n;
        int cb_x = a.cb[0], cb_y = a.cb[1], cb_l = a.cb[2], cb_a = a.cb[3];
        if (c->e.position == P_FIXED && !fixo_vira_abs) { cb_x = 0; cb_y = 0; cb_l = mo->vw; cb_a = mo->vh; }
        posicionar_abs(c, cb_x, cb_y, cb_l, cb_a, a.sx, a.sy);
        ctx_cur = a.ctx; ctx_real = a.real; cam_cur = a.cam;
        if (c->e.position == P_FIXED && !fixo_vira_abs && mo->n_cams < 64) { camada_t *k = &mo->cams[mo->n_cams++]; k->fixo = 1; cam_cur = mo->n_cams; }
        int salvo[4];
        memcpy(salvo, mo->clip, sizeof salvo);
        memcpy(mo->clip, a.clip, sizeof salvo);
        int ax = c->x, ay = c->y;
        c->x = 0; c->y = 0;
        bool era = c->e.position == P_ABSOLUTE || c->e.position == P_FIXED;
        uint8_t pos = c->e.position;
        medida_t pos_salva[4];
        memcpy(pos_salva, c->e.pos, sizeof pos_salva);
        c->e.position = P_RELATIVE;     /* para achatar não tratar de novo; vira bloco de contenção */
        c->e.pos[0].u = c->e.pos[1].u = c->e.pos[2].u = c->e.pos[3].u = U_AUTO;
        achatar(c, ax, ay, cb_x, cb_y, cb_l, cb_a);
        c->e.position = pos;
        memcpy(c->e.pos, pos_salva, sizeof pos_salva);
        (void)era;
        c->x = ax; c->y = ay;
        memcpy(mo->clip, salvo, sizeof salvo);
    }
    if (!ini) { ctx_cur = ctx_real = &ctx_raiz; b_cur = B_INLINE; cam_cur = 0; }
}

/* ordem de pintura de dois comandos (ou regiões): sobe até o contexto comum e compara as camadas */
static int cmp_ordem(ctx_m *A, uint16_t ab, int as, ctx_m *B, uint16_t bb, int bs)
{
    while (A->prof > B->prof) { ab = A->b; as = A->seq; A = A->pai; }
    while (B->prof > A->prof) { bb = B->b; bs = B->seq; B = B->pai; }
    while (A != B) { ab = A->b; as = A->seq; A = A->pai; bb = B->b; bs = B->seq; B = B->pai; }
    if (ab != bb) return ab < bb ? -1 : 1;
    return as < bs ? -1 : as > bs;
}
static int cmp_cmd(const cmd_t *x, const cmd_t *y) { return cmp_ordem(x->ctx, x->b, x->seq, y->ctx, y->b, y->seq); }
/* ordena os comandos na ordem de pintura (merge sort) */
static void ordenar_camadas(void)
{
    int n = mo->n_cmds;
    bool ordenado = true;
    for (int i = 1; i < n && ordenado; i++) if (cmp_cmd(&mo->cmds[i - 1], &mo->cmds[i]) > 0) ordenado = false;
    if (ordenado) return;
    cmd_t *t = aloca((size_t)n * sizeof(cmd_t));
    if (!t) return;
    for (int w = 1; w < n; w *= 2) {
        for (int i = 0; i < n; i += 2 * w) {
            int a = i, m = i + w < n ? i + w : n, b = m, f = i + 2 * w < n ? i + 2 * w : n, k = i;
            while (a < m && b < f) t[k++] = cmp_cmd(&mo->cmds[b], &mo->cmds[a]) < 0 ? mo->cmds[b++] : mo->cmds[a++];
            while (a < m) t[k++] = mo->cmds[a++];
            while (b < f) t[k++] = mo->cmds[b++];
        }
        memcpy(mo->cmds, t, (size_t)n * sizeof(cmd_t));
    }
    libera(t);
}
static int desloc_camada(motor_t *m, int cam, int rol)
{
    if (!cam || cam > m->n_cams) return 0;
    camada_t *k = &m->cams[cam - 1];
    if (k->fixo) return rol;
    int d = rol + k->topo - k->y0;
    if (d < 0) d = 0;
    if (d > k->lim) d = k->lim;
    return d;
}

/* ================================================================ API */

static char *folhas_txt[64]; static int folhas_n[64]; static int n_folhas; static char *folhas_base[64];

static int largura_regras = -1;
static bool forcar_regras;     /* el zoom cambió: hay que volver a leer las hojas con las medidas nuevas (D489) */

motor_t *motor_novo(const motor_ganchos_t *g)
{
    /* estado estático vinha da arena do motor anterior: zera */
    itens = NULL; n_itens = cap_itens = 0;
    largura_regras = -1; n_folhas = 0; n_adiados = 0;
    motor_t *m = aloca(sizeof(motor_t));
    if (!m) return NULL;
    memset(m, 0, sizeof *m);
    m->arr_n = -1;
    if (g) m->g = *g;
    return m;
}

static bool fonte_em_cache(fonte_t *f);
void motor_fim(motor_t *m)
{
    if (!m) return;
    for (int i = 0; i < m->n_imgs; i++) { if (m->imgs[i].px) libera(m->imgs[i].px); libera(m->imgs[i].dados); }
    for (int i = 0; i < m->n_faces; i++) {
        for (int j = 0; j < m->faces[i].n_inst; j++) if (m->faces[i].inst[j].f) fonte_fechar(m->faces[i].inst[j].f);
        if (m->faces[i].obl) fonte_fechar(m->faces[i].obl);
        if (m->faces[i].f && !fonte_em_cache(m->faces[i].f)) fonte_fechar(m->faces[i].f);
    }
    while (m->blocos) { bloco_m *b = m->blocos; m->blocos = b->prox; libera(b); }
    while (m->frag_blocos) { bloco_m *b = m->frag_blocos; m->frag_blocos = b->prox; libera(b); }
    libera(m);
    n_folhas = 0;
}

static no_m *proximo_no(no_m *n)
{
    if (n->filho) return n->filho;
    while (n && !n->prox) n = n->pai;
    return n ? n->prox : NULL;
}

/* O candidato de um srcset que serve a uma tela normal (1x, ou a largura mais
 * próxima de 800 px por cima), se for de um formato que o motor lê. NULL = usar o src. */
static const char *srcset_escolher(motor_t *m, const char *ss, const char *tipo)
{
    if (!ss || !ss[0]) return NULL;
    if (tipo && (strstr_m(tipo, "avif") || strstr_m(tipo, "jxl") || strstr_m(tipo, "heic"))) return NULL;   /* WebP sí (D681) */
    const char *melhor = NULL; int nm = 0, nota_m = -1;
    for (const char *p = ss; *p;) {
        while (*p && (eh_esp(*p) || *p == ',')) p++;
        const char *u0 = p;
        while (*p && !eh_esp(*p)) p++;
        int nu = (int)(p - u0);
        while (nu > 0 && u0[nu - 1] == ',') nu--;      /* "a.png, b.png 2x" */
        while (*p && eh_esp(*p)) p++;
        int u = 0, v = 100; char d = 'x';
        if (*p && *p != ',' && nu == (int)(p - u0) - 0) { }
        if (eh_dig(*p) || *p == '.') { v = num100(p, (int)tam_texto(p), &u); d = (char)(p[u] | 32); }
        while (*p && *p != ',') p++;
        if (nu <= 0 || nu > 580) continue;
        int nota;     /* quanto maior, melhor */
        if (d == 'w') { int w = v / 100; nota = w >= 800 ? 100000 - (w - 800) : w; }
        else nota = v == 100 ? 200000 : 100000 - (v > 100 ? v - 100 : (100 - v) * 4);
        if (nota > nota_m) { nota_m = nota; melhor = u0; nm = nu; }
    }
    if (!melhor) return NULL;
    char *r = m_dup(m, melhor, nm);
    if (!r || strstr_m(r, ".avif") || strstr_m(r, ".jxl")) return NULL;
    return r;
}

/* url() relativos de uma folha externa valem a partir da folha: reescreve absolutos */
static char *absolutizar_urls(motor_t *m, const char *t, int *n, const char *base)
{
    int extra = 0;
    for (int i = 0; i + 4 < *n; i++) if (igual_n(t + i, "url(", 4)) extra += 600;
    if (!extra) return m_dup(m, t, *n);
    char *d = m_novo(m, *n + extra + 1);
    if (!d) return m_dup(m, t, *n);
    int k = 0;
    for (int i = 0; i < *n;) {
        if (i + 4 < *n && igual_n(t + i, "url(", 4)) {
            memcpy(d + k, t + i, 4); k += 4; i += 4;
            while (i < *n && t[i] == ' ') i++;
            char q = 0;
            if (i < *n && (t[i] == '"' || t[i] == '\'')) q = t[i++];
            int ini = i;
            while (i < *n && (q ? t[i] != q : t[i] != ')')) i++;
            int len = i - ini;
            if (q) i++;
            char rel[600], abs[600];
            int lc = len < 599 ? len : 599;
            memcpy(rel, t + ini, (size_t)lc); rel[lc] = 0;
            if (len < 599 && !comeca_com(rel, "data:") && rel[0] != '#') {
                juntar(base, rel, abs, sizeof abs);
                int la = (int)tam_texto(abs);
                d[k++] = '"'; memcpy(d + k, abs, (size_t)la); k += la; d[k++] = '"';
            } else {
                if (q) d[k++] = q;
                memcpy(d + k, t + ini, (size_t)len); k += len;
                if (q) d[k++] = q;
            }
            continue;
        }
        d[k++] = t[i++];
    }
    d[k] = 0;
    *n = k;
    return d;
}
static void guardar_folha(motor_t *m, const char *t, int n, const char *base);

/* @import no começo de uma folha (D271): baixa as folhas importadas e guarda-as
 * antes desta. Conta para o limite de folhas da página (não há ciclos sem fim). */
static void importar_folhas(motor_t *m, const char *t, int n, const char *base)
{
    int i = 0;
    while (i < n) {
        while (i < n && (eh_esp(t[i]) || t[i] == ';')) i++;
        if (i + 1 < n && t[i] == '/' && t[i + 1] == '*') { i += 2; while (i + 1 < n && !(t[i] == '*' && t[i + 1] == '/')) i++; i += 2; continue; }
        if (i + 4 < n && igual_n(t + i, "<!--", 4)) { i += 4; continue; }
        if (i + 8 < n && igual_n(t + i, "@charset", 8)) { while (i < n && t[i] != ';') i++; continue; }
        if (!(i + 7 < n && igual_n(t + i, "@import", 7))) break;      /* os @import só valem antes das regras */
        i += 7;
        while (i < n && eh_esp(t[i])) i++;
        if (i + 4 < n && igual_n(t + i, "url(", 4)) { i += 4; while (i < n && eh_esp(t[i])) i++; }
        char q = 0;
        if (i < n && (t[i] == '"' || t[i] == '\'')) q = t[i++];
        int ini = i;
        while (i < n && (q ? t[i] != q : (t[i] != ')' && t[i] != ';' && !eh_esp(t[i])))) i++;
        int len = i - ini;
        int resto = i;
        while (i < n && t[i] != ';') i++;
        bool impressao = false;      /* @import "x.css" print; */
        for (int k = resto; k + 5 <= i; k++) if (igual_n(t + k, "print", 5)) impressao = true;
        for (int k = resto; k + 6 <= i; k++) if (igual_n(t + k, "screen", 6) || igual_n(t + k, "all", 3)) impressao = false;
        if (len <= 0 || len >= 580 || impressao || !m->g.baixar || m->folhas >= 48) continue;
        char rel[600], u[600];
        memcpy(rel, t + ini, (size_t)len); rel[len] = 0;
        juntar(base ? base : m->url, rel, u, sizeof u);
        unsigned tam = 0;
        m->folhas++;
        uint8_t *d = m->g.baixar(u, &tam);
        if (d) { guardar_folha(m, (const char *)d, (int)tam, u); libera(d); }
    }
}

static void guardar_folha(motor_t *m, const char *t, int n, const char *base)
{
    if (n <= 0) return;
    importar_folhas(m, t, n, base);
    if (n_folhas >= 64) return;
    folhas_base[n_folhas] = base ? m_dup(m, base, (int)tam_texto(base)) : NULL;
    if (base) { folhas_txt[n_folhas] = absolutizar_urls(m, t, &n, base); folhas_n[n_folhas++] = n; return; }
    folhas_txt[n_folhas] = m_dup(m, t, n);
    folhas_n[n_folhas++] = n;
}

void motor_ler(motor_t *m, const char *html, int n, const char *url)
{
    mo = m;
    m->foco = NULL;
    m->n_trans = 0;      /* a página é nova: as transições antigas são esquecidas */
    n_folhas = 0;
    copia_texto(m->url, url ? url : "", sizeof m->url);
    ler_html_m(m, html, n);
    char u[600];
    for (no_m *q = m->raiz; q; q = proximo_no(q)) {
        if (q->texto) continue;
        if (igual(q->tag, "base")) { const char *h = atributo_m(q, "href"); if (h) { juntar(m->url, h, u, sizeof u); copia_texto(m->url, u, sizeof m->url); } }
        if (igual(q->tag, "title") && q->filho && q->filho->texto && !m->titulo[0]) {
            int k = 0;
            for (int i = 0; i < q->filho->nt && k < 126; i++) { char c = q->filho->t[i]; if (eh_esp(c)) { if (k && m->titulo[k - 1] != ' ') m->titulo[k++] = ' '; } else m->titulo[k++] = c; }
            while (k && m->titulo[k - 1] == ' ') k--;
            m->titulo[k] = 0;
        }
        if (igual(q->tag, "style") && q->filho && q->filho->texto) {
            const char *md = atributo_m(q, "media");
            if (!md || media_ok(m, md, (int)tam_texto(md)) || 1) guardar_folha(m, q->filho->t, q->filho->nt, NULL);
        }
        if (igual(q->tag, "link")) {
            const char *rel = atributo_m(q, "rel"), *h = atributo_m(q, "href");
            const char *lm = atributo_m(q, "media");
            bool so_impressao = lm && (strstr_m(lm, "print") || strstr_m(lm, "speech")) && !strstr_m(lm, "screen") && !strstr_m(lm, "all");
            if (rel && h && strstr_m(rel, "stylesheet") && !strstr_m(rel, "alternate") && !so_impressao && m->g.baixar && m->folhas < 48) {
                juntar(m->url, h, u, sizeof u);
                unsigned tam = 0;
                uint8_t *d = m->g.baixar(u, &tam);
                m->folhas++;
                if (d) { guardar_folha(m, (const char *)d, (int)tam, u); libera(d); }
            }
        }
        if ((igual(q->tag, "video") || igual(q->tag, "audio")) && m->g.video && m->n_imgs < MAX_IMGS_M) {
            /* <video src> o su primer <source src> (D276): el hueco de imgs lleva la URL con el
             * prefijo "video:" y no se descarga (tentou); el cuadro lo da el gancho al pintar.
             * No toca q->img (es del póster, D271): se encuentra con video_slot(). */
            const char *vs = video_src_de(q);
            if (vs) {
                char v[640];
                copia_texto(v, "video:", sizeof v);
                juntar(m->url, vs, v + 6, (int)sizeof v - 6);
                int idx = m->n_imgs++;
                m->imgs[idx].url = m_dup(m, v, (int)tam_texto(v));
                m->imgs[idx].tentou = 1;
            }
        }
        if (igual(q->tag, "img") || (igual(q->tag, "input") && atributo_m(q, "src")) || (igual(q->tag, "video") && atributo_m(q, "poster"))) {
            const char *src = atributo_m(q, igual(q->tag, "video") ? "poster" : "src");
            if (igual(q->tag, "img")) {     /* <picture><source srcset> e <img srcset> (D271) */
                const char *melhor = NULL;
                if (q->pai && igual(q->pai->tag, "picture"))
                    for (no_m *f = q->pai->filho; f && f != q && !melhor; f = f->prox)
                        if (!f->texto && igual(f->tag, "source") && !atributo_m(f, "media")) melhor = srcset_escolher(m, atributo_m(f, "srcset"), atributo_m(f, "type"));
                if (!melhor) melhor = srcset_escolher(m, atributo_m(q, "srcset"), NULL);
                if (melhor) src = melhor;
            }
            if (!src || !src[0] || comeca_com(src, "data:")) { const char *ds = atributo_m(q, "data-src"); if (ds) src = ds; }
            if (!src || !src[0] || comeca_com(src, "data:")) { const char *ss = atributo_m(q, "srcset"); if (ss && ss[0]) { int k = 0; while (ss[k] && !eh_esp(ss[k]) && ss[k] != ',') k++; src = m_dup(m, ss, k); } }
            if (!src || !src[0]) continue;
            if (comeca_com(src, "data:")) { q->img = imagem_idx(m, src); continue; }
            juntar(m->url, src, u, sizeof u);
            int idx = -1;
            for (int i = 0; i < m->n_imgs; i++) if (igual(m->imgs[i].url, u)) { idx = i; break; }
            if (idx < 0 && m->n_imgs < MAX_IMGS_M) { idx = m->n_imgs++; m->imgs[idx].url = m_dup(m, u, (int)tam_texto(u)); }   /* D681: antes 96 (elpais trae más) */
            q->img = idx;
        }
    }
}

/* data:[tipo][;base64],dados -> bytes (aloca) */
static uint8_t *dados_url(const char *u, unsigned *n)
{
    const char *v = acha_char(u, ',');
    if (!v) return NULL;
    bool b64 = false;
    for (const char *p = u; p < v; p++) if (igual_n(p, ";base64", 7)) b64 = true;
    v++;
    int tam = (int)tam_texto(v);
    uint8_t *d = aloca((unsigned)tam + 1);
    if (!d) return NULL;
    unsigned k = 0;
    if (b64) {
        unsigned acc = 0; int bits = 0;
        for (int i = 0; i < tam; i++) {
            char c = v[i]; int x;
            if (c >= 'A' && c <= 'Z') x = c - 'A'; else if (c >= 'a' && c <= 'z') x = c - 'a' + 26;
            else if (c >= '0' && c <= '9') x = c - '0' + 52; else if (c == '+' || c == '-') x = 62; else if (c == '/' || c == '_') x = 63;
            else continue;
            acc = acc << 6 | (unsigned)x; bits += 6;
            if (bits >= 8) { bits -= 8; d[k++] = (uint8_t)(acc >> bits); }
        }
    } else {
        for (int i = 0; i < tam; i++) {
            if (v[i] == '%' && i + 2 < tam) {
                int h = 0;
                for (int j = 1; j <= 2; j++) { char c = (char)(v[i + j] | 32); h = h * 16 + (c >= 'a' ? c - 'a' + 10 : c - '0'); }
                d[k++] = (uint8_t)h; i += 2;
            } else d[k++] = (uint8_t)v[i];
        }
    }
    d[k] = 0;
    *n = k;
    return d;
}

/* Fontes da web por URL, valendo a página toda (o motor da tela e o das medidas
 * do JavaScript usam as mesmas; abrir uma WOFF2 de novo custa caro). */
static struct { char *url; fonte_t *f; } cache_f[32]; static int n_cache_f;
void motor_fontes_limpar(void)
{
    for (int i = 0; i < n_cache_f; i++) { libera(cache_f[i].url); if (cache_f[i].f) fonte_fechar(cache_f[i].f); }
    n_cache_f = 0;
}
static fonte_t *fonte_de_dados(motor_t *m, const char *url, const char *fam, uint8_t *d, unsigned n);
static fonte_t *fonte_da_url(motor_t *m, const char *url, const char *fam)
{
    for (int i = 0; i < n_cache_f; i++) if (compara_texto(cache_f[i].url, url) == 0) return cache_f[i].f;
    unsigned n = 0;
    uint8_t *d = m->g.baixar ? m->g.baixar(url, &n) : NULL;
    return fonte_de_dados(m, url, fam, d, n);
}
/* La fuente con los bytes ya bajados (se queda con d; NULL = no se pudo bajar). D522. */
static fonte_t *fonte_de_dados(motor_t *m, const char *url, const char *fam, uint8_t *d, unsigned n)
{
    (void)m;
    for (int i = 0; i < n_cache_f; i++) if (compara_texto(cache_f[i].url, url) == 0) { libera(d); return cache_f[i].f; }
    fonte_t *f = d ? fonte_abrir(d, n) : NULL;
    if (d) libera(d);
    if (n_cache_f < 32) {
        int k = (int)tam_texto(url);
        char *u = aloca((unsigned)k + 1);
        if (u) { memcpy(u, url, (size_t)k + 1); cache_f[n_cache_f].url = u; cache_f[n_cache_f].f = f; n_cache_f++; }
    }
    registrar("cipo: fonte %s %s (%u bytes)\n", fam, f ? "ok" : "nao abriu", n);
    return f;
}
static bool fonte_em_cache(fonte_t *f) { for (int i = 0; i < n_cache_f; i++) if (cache_f[i].f == f) return true; return false; }

/* Las direcciones que motor_imagens bajaría a continuación, en su mismo orden (fuentes web, luego
 * fondos y fotos), sin bajarlas: el Cipó las pide por adelantado con varios hilos (D373). */
int motor_urls_pendentes(motor_t *m, const char **urls, int max)
{
    int k = 0;
    for (int i = 0; i < m->n_faces && k < max; i++)
        if (!m->faces[i].tentou && m->faces[i].quer && m->g.baixar) urls[k++] = m->faces[i].url;
    for (int pas = 1; pas >= 0 && k < max; pas--)
        for (int i = 0; i < m->n_imgs && k < max; i++) {
            imagem_m *im = &m->imgs[i];
            if (im->tentou || im->prio != pas || !m->g.baixar || comeca_com(im->url, "data:")) continue;
            urls[k++] = im->url;
        }
    return k;
}

/* ---- D681: memoria de las imágenes ----
 * Los píxeles de una foto ocupan mucho más que el archivo (una de 800x600: 1,9 MB contra 60-150 KB de
 * JPEG o WebP). Con los bytes del archivo guardados, los píxeles se pueden (1) reducir al tamaño con que se
 * muestran, con media de área, y (2) liberar cuando la imagen queda lejos de la vista y se pasa del
 * presupuesto, para decodificarlos otra vez al volver a pintarla. */
#define IMG_DADOS_MAX (2u * 1024 * 1024)   /* archivos mayores: no se guardan (y sus píxeles no se liberan) */
bool web_imagem_decodificar(const uint8_t *d, unsigned n, uint32_t **px, int *l, int *a);
static unsigned est_reduzidas, est_liberadas, est_redecod;

static void imagem_ver_alfa(imagem_m *im)
{
    im->alfa = 0;
    for (size_t i = 0, t = (size_t)im->l * (size_t)im->a; i < t; i++)
        if ((im->px[i] >> 24) != 255) { im->alfa = 1; break; }
}

/* Píxeles recién decodificados de un mapa de bits: tamaño natural, alfa y copia de los bytes. */
static void imagem_guardar(imagem_m *im, uint32_t *px, int l, int a, const uint8_t *d, unsigned n)
{
    im->px = px; im->l = l; im->a = a;
    if (im->nl <= 0) { im->nl = l; im->na = a; }
    imagem_ver_alfa(im);
    if (d && n && !im->dados && n <= IMG_DADOS_MAX && (uint64_t)n * 2 < (uint64_t)l * (uint64_t)a * 4) {
        im->dados = aloca(n);
        if (im->dados) { memcpy(im->dados, d, n); im->n_dados = n; }
    }
}

/* El tamaño al que conviene tener los píxeles: el natural escalado para cubrir lo que se muestra
 * (quer_l x quer_a, sin ampliar). 0 = no se sabe aún (el natural). */
static void imagem_alvo(const imagem_m *im, int *l, int *a)
{
    int nl = img_nl(im), na = img_na(im);
    *l = nl; *a = na;
    if (im->quer_l <= 0 || im->quer_a <= 0 || nl <= 0 || na <= 0) return;
    /* escala = max(quer_l / nl, quer_a / na), en 16.16 */
    int64_t ex = ((int64_t)im->quer_l << 16) / nl, ey = ((int64_t)im->quer_a << 16) / na, e = ex > ey ? ex : ey;
    if (e >= 65536) return;
    int tl = (int)(((int64_t)nl * e + 65535) >> 16), ta = (int)(((int64_t)na * e + 65535) >> 16);
    *l = tl < 1 ? 1 : tl; *a = ta < 1 ? 1 : ta;
}

/* Reduce los píxeles a l x a si así se ahorra al menos un 30 %. */
static void imagem_reduzir(imagem_m *im, int l, int a)
{
    if (!im->px || l >= im->l || a >= im->a || (int64_t)l * a * 10 > (int64_t)im->l * im->a * 7) return;
    uint32_t *n = imagem_reduzir_argb(im->px, im->l, im->a, l, a);
    if (!n) return;
    libera(im->px);
    im->px = n; im->l = l; im->a = a;
    est_reduzidas++;
}

/* Que haya píxeles para pintar: si se liberaron, se decodifican otra vez de los bytes guardados. */
static bool img_garantir(imagem_m *im)
{
    if (im->px) return true;
    if (!im->dados) return false;
    uint32_t *px; int l, a;
    if (!web_imagem_decodificar(im->dados, im->n_dados, &px, &l, &a) || l <= 0 || a <= 0) {
        libera(im->dados); im->dados = NULL; im->n_dados = 0;
        return false;
    }
    im->px = px; im->l = l; im->a = a;
    est_redecod++;
    int tl, ta;
    imagem_alvo(im, &tl, &ta);
    if (tl < im->l || ta < im->a) {
        uint32_t *n = imagem_reduzir_argb(im->px, im->l, im->a, tl < im->l ? tl : im->l, ta < im->a ? ta : im->a);
        if (n) { libera(im->px); im->px = n; im->l = tl < im->l ? tl : im->l; im->a = ta < im->a ? ta : im->a; est_reduzidas++; }
    }
    return true;
}

static int64_t img_bytes(const imagem_m *im) { return im->px ? (int64_t)im->l * im->a * 4 : 0; }

bool motor_imagens_memoria(motor_t *m, int y0, int y1, unsigned orcamento_kb)
{
    if (!m || !m->n_imgs) return false;
    /* lo que pide cada imagen (el mayor tamaño con que se dibuja) y lo cerca que está de la vista */
    for (int i = 0; i < m->n_imgs; i++) { m->imgs[i].quer_l = m->imgs[i].quer_a = 0; m->imgs[i].dist = 0x7fffffff; }
    for (int k = 0; k < m->n_cmds; k++) {
        const cmd_t *c = &m->cmds[k];
        if ((c->tipo != C_IMG && c->tipo != C_IMGR && c->tipo != C_MASK) || c->img < 0 || c->img >= m->n_imgs) continue;
        imagem_m *im = &m->imgs[c->img];
        int l = c->tipo == C_IMGR ? c->ol : c->l, a = c->tipo == C_IMGR ? c->oa : c->a;
        if (l > im->quer_l) im->quer_l = l;
        if (a > im->quer_a) im->quer_a = a;
        int d = c->cam ? 0 : c->y + c->a < y0 ? y0 - (c->y + c->a) : c->y > y1 ? c->y - y1 : 0;
        if (c->tipo == C_IMGR) d = 0;   /* transformadas: la caja puede no ser la pintada; como visibles */
        if (d < im->dist) im->dist = d;
    }
    bool mudou = false;
    int64_t total = 0;
    int vh = y1 - y0 > 0 ? y1 - y0 : 600;
    for (int i = 0; i < m->n_imgs; i++) {
        imagem_m *im = &m->imgs[i];
        if (im->svg || !im->dados) { total += img_bytes(im); continue; }
        if (im->px) {
            int tl, ta;
            imagem_alvo(im, &tl, &ta);
            /* se muestra más grande que los píxeles (zoom, ventana más ancha): de nuevo desde los bytes */
            if ((im->l < tl * 9 / 10 || im->a < ta * 9 / 10) && im->l < img_nl(im)) { libera(im->px); im->px = NULL; mudou |= im->dist == 0; }
            else imagem_reduzir(im, tl, ta);
        }
        total += img_bytes(im);
    }
    /* por encima del presupuesto: fuera lo más lejano (nunca lo visible) */
    int64_t orc = (int64_t)orcamento_kb * 1024;
    while (total > orc) {
        imagem_m *pior = NULL;
        for (int i = 0; i < m->n_imgs; i++) {
            imagem_m *im = &m->imgs[i];
            if (!im->px || !im->dados || im->svg || im->dist <= vh / 2) continue;
            if (!pior || im->dist > pior->dist || (im->dist == pior->dist && img_bytes(im) > img_bytes(pior))) pior = im;
        }
        if (!pior) break;
        total -= img_bytes(pior);
        libera(pior->px); pior->px = NULL;
        est_liberadas++;
    }
    /* lo que está a menos de una pantalla y no tiene píxeles: se adelanta (como mucho ~25 ms por vuelta) */
    unsigned t0 = tempo_ms();
    for (int i = 0; i < m->n_imgs && tempo_ms() - t0 < 25; i++) {
        imagem_m *im = &m->imgs[i];
        if (im->px || !im->dados || im->svg || im->dist > vh || total + (int64_t)img_nl(im) * img_na(im) * 4 > orc) continue;
        if (img_garantir(im)) total += img_bytes(im);
    }
    return mudou;
}

void motor_imagens_estat(motor_t *m, motor_imgs_estat_t *e)
{
    memset(e, 0, sizeof *e);
    if (!m) return;
    for (int i = 0; i < m->n_imgs; i++) {
        imagem_m *im = &m->imgs[i];
        if (im->px) { e->com_px++; e->kb_px += (unsigned)(img_bytes(im) / 1024); }
        if (im->dados) { e->com_dados++; e->kb_dados += im->n_dados / 1024; }
        if (im->dados && !im->px) e->sem_px++;
    }
    e->reduzidas = est_reduzidas; e->liberadas = est_liberadas; e->redecod = est_redecod;
}

/* Lo que llega de una imagen: SVG (guarda el texto) o mapa de bits (lo decodifica el gancho).
 * No se queda con d. */
static void imagem_receber(motor_t *m, imagem_m *im, const uint8_t *d, unsigned n)
{
    int l, a;
    uint32_t *px = NULL;
    if (svg_tamanho((const char *)d, (int)n, &l, &a)) {   /* SVG: guarda o texto; rasteriza no tamanho natural agora e no exibido depois */
        im->svg = m_dup(m, (const char *)d, (int)n); im->svg_n = (int)n; im->nl = l; im->na = a;
        motor_t *antes = mo; mo = m;
        svg_no_tamanho(im, l > 2048 ? 2048 : l, a > 2048 ? 2048 : a, 0xFF000000u);
        mo = antes;
    }
    else if (m->g.imagem && m->g.imagem(d, n, &px, &l, &a)) imagem_guardar(im, px, l, a, d, n);
}

/* D522: el navegador baja los recursos con sus hilos y los entrega en el orden en que llegan, no en el
 * de motor_imagens. d = los bytes (el motor se queda con ellos; NULL = no se pudo bajar); px = la imagen
 * ya decodificada por el hilo (el motor se queda con ella; NULL = decodificar aquí). Devuelve cuántos
 * huecos (imágenes o fuentes) la esperaban; 0 = nadie, y se libera todo. */
int motor_entregar(motor_t *m, const char *url, uint8_t *d, unsigned n, uint32_t *px, int l, int a)
{
    int k = 0;
    for (int i = 0; i < m->n_imgs; i++) {
        imagem_m *im = &m->imgs[i];
        if (im->tentou || compara_texto(im->url, url) != 0) continue;
        im->tentou = 1;
        k++;
        if (px) {
            uint32_t *c = px;
            if (k > 1) {   /* la misma imagen en otro hueco: una copia (cada hueco libera la suya) */
                c = aloca((size_t)l * (size_t)a * 4);
                if (c) memcpy(c, px, (size_t)l * (size_t)a * 4);
            }
            if (c) imagem_guardar(im, c, l, a, d, n);
        } else if (d) imagem_receber(m, im, d, n);
    }
    if (px && !k) libera(px);
    for (int i = 0; i < m->n_faces; i++) {
        if (m->faces[i].tentou || !m->faces[i].quer || compara_texto(m->faces[i].url, url) != 0) continue;
        m->faces[i].tentou = 1;
        k++;
        m->faces[i].f = fonte_de_dados(m, url, m->fams[m->faces[i].fam], d, n);   /* la primera se queda con d; las demás, de la caché */
        d = NULL;
    }
    libera(d);
    return k;
}

/* D522: la misma resolución de direcciones que usa el motor (el navegador la usa para pedir las
 * hojas de estilo antes de que el motor las pida, y que coincidan). */
void motor_juntar_url(const char *base, const char *rel, char *s, int max) { juntar(base, rel, s, max); }

/* D522: las imágenes data: (sin red), de una vez. Devuelve cuántas. */
int motor_imagens_locais(motor_t *m)
{
    int k = 0;
    for (int i = 0; i < m->n_imgs; i++) {
        imagem_m *im = &m->imgs[i];
        if (im->tentou || !comeca_com(im->url, "data:")) continue;
        im->tentou = 1;
        k++;
        unsigned n = 0;
        uint8_t *d = dados_url(im->url, &n);
        if (d) { imagem_receber(m, im, d, n); libera(d); }
    }
    return k;
}

int motor_imagens(motor_t *m, int max)
{
    int k = 0;
    /* fontes da web das famílias que o texto usa: chegam antes das imagens (mudam a diagramação) */
    for (int i = 0; i < m->n_faces && k < max; i++) {
        if (m->faces[i].tentou || !m->faces[i].quer || !m->g.baixar) continue;
        m->faces[i].tentou = 1;
        k++;
        m->faces[i].f = fonte_da_url(m, m->faces[i].url, m->fams[m->faces[i].fam]);
    }
    for (int pas = 1; pas >= 0 && k < max; pas--)      /* primero los fondos (prio), luego las fotos */
    for (int i = 0; i < m->n_imgs && k < max; i++) {
        imagem_m *im = &m->imgs[i];
        if (im->tentou || im->prio != pas) continue;
        im->tentou = 1;
        k++;
        unsigned n = 0;
        uint8_t *d = NULL;
        if (comeca_com(im->url, "data:")) d = dados_url(im->url, &n);
        else if (m->g.baixar) d = m->g.baixar(im->url, &n);
        if (!d) continue;
        imagem_receber(m, im, d, n);
        libera(d);
    }
    return k;
}

static void limpar_layout(no_m *n)
{
    for (no_m *q = n; q; q = proximo_no(q)) {
        q->max_c = q->min_c = -1;
        q->colapso = 0;
        q->alvo = -1;
        q->x = q->y = q->l = q->a = 0;
        q->frags = q->frags_fim = NULL;
    }
}


static void zerar_pintado(no_m *n) { for (; n; n = n->prox) { n->pintado = 0; if (n->filho) zerar_pintado(n->filho); } }
static int layout_interno(motor_t *m, int largura, int altura_tela);
static motor_t *arg_m; static int arg_l, arg_a, arg_r;
static void layout_na_pilha(void) { arg_r = layout_interno(arg_m, arg_l, arg_a); }

/* O layout é recursivo e a pilha dos programas é pequena: roda numa própria. */
int motor_layout(motor_t *m, int largura, int altura_tela)
{
#ifdef MOTOR_HOST
    return layout_interno(m, largura, altura_tela);
#else
    static char *pilha;
    enum { PILHA_MOTOR = 2 * 1024 * 1024 };
    if (!pilha) pilha = aloca(PILHA_MOTOR);
    if (!pilha) return layout_interno(m, largura, altura_tela);
    arg_m = m; arg_l = largura; arg_a = altura_tela;
    char *topo = pilha + PILHA_MOTOR - 16;
    void (*f)(void) = layout_na_pilha;
    static int diag_layout;
    unsigned t0 = tempo_ms();
    __asm__ volatile("movl %%esp, %%ebx\n\tmovl %0, %%esp\n\tcall *%1\n\tmovl %%ebx, %%esp"
                     :: "r"(topo), "r"(f) : "ebx", "eax", "ecx", "edx", "memory", "cc");
    if (diag_layout < 40 && tempo_ms() - t0 >= 50) { diag_layout++; registrar("cipo: layout %u ms\n", tempo_ms() - t0); }   /* solo los lentos */
    return arg_r;
#endif
}

/* Del árbol ya maquetado, la lista de comandos de pintura y las regiones del ratón. Se repite sin
 * maquetar cuando solo cambia el desplazamiento de un bloque con overflow (D489). */
static void construir_cmds(motor_t *m, int largura, int altura_tela)
{
    mo = m;
    m->n_cmds = 0; m->n_regs = 0; m->n_rols = 0; n_adiados = 0; m->n_cams = 0; ctx_cur = ctx_real = &ctx_raiz; b_cur = B_INLINE; seq_cur = 1; cam_cur = 0;
    m->clip[0] = -INF; m->clip[1] = -INF; m->clip[2] = INF; m->clip[3] = INF;
    achatar(m->raiz, 0, 0, 0, 0, largura, altura_tela);
    achatar_adiados(0, 0);
    ordenar_camadas();
}

static int diag_css;   /* líneas de diagnóstico de la cascada que quedan por escribir (cipo-web-real.md) */
static int layout_interno(motor_t *m, int largura, int altura_tela)
{
    mo = m;
    if (!m->raiz) return 0;
    bool inc_medidas = true;
    { int z = m->zoom ? m->zoom : 100; if (z != zoom_pct) { zoom_pct = z; forcar_regras = true; } }
    zerar_pintado(m->raiz);
    m->vw = largura; m->vh = altura_tela;
    if (largura_regras != largura || !m->n_regras || forcar_regras) {
        forcar_regras = false;
        unsigned t_css = tempo_ms();
        m->n_regras = 0; m->n_univ = 0; m->n_anims = 0;
        if (m->cap_baldes) memset(m->baldes, 0, sizeof(balde_t) * (size_t)m->cap_baldes);
        m->n_baldes = 0;
        ler_folha(m, folha_padrao, (int)sizeof folha_padrao - 1, 0);
        ua_fim = m->n_regras;
        for (int i = 0; i < n_folhas; i++) {
            int antes = m->n_regras;
            base_folha = folhas_base[i];
            if (largura_regras >= 0) { ler_folha_sem_faces = 1; }
            ler_folha(m, folhas_txt[i], folhas_n[i], 0);
            ler_folha_sem_faces = 0; base_folha = NULL;
            if (largura_regras < 0) registrar("cipo: css %d regras\n", m->n_regras - antes);
        }
        if (largura_regras < 0) registrar("cipo: css total %d regras, %d universales, %d claves en el indice\n", m->n_regras, m->n_univ, m->n_baldes);
        bool primeira = largura_regras < 0;
        largura_regras = largura;
        unsigned t_casc = tempo_ms();
        cont_cand = cont_bate = cont_decl = cont_var = cont_var_pasos = 0;
        has_resto = 200000;
        estilizar_tudo(m, m->raiz);
        normalizar(m, m->raiz);
        has_resto = 200000;
        estilizar_tudo(m, m->raiz);
        if (primeira || diag_css < 30) {
            diag_css++;
            registrar("cipo: css leer %u ms, cascada %u ms (%d nodos; candidatas %u, casan %u, decl %u, var %u en %u pasos, :has %d)\n", t_casc - t_css, tempo_ms() - t_casc, m->qtd_nos,
                      cont_cand, cont_bate, cont_decl, cont_var, cont_var_pasos, 200000 - has_resto);
        }
        m->ger_estilo++;      /* a cascata mudou: a base das animações é a nova */
        trans_detetar(m, m->ms_anim);   /* as transições começam aqui */
        css_analisar(m);      /* D488: com :has() a cascata do DOM mutável é sempre completa */
        dom_limpar_marcas(m->raiz);
        m->inc_ok = true; m->faixa_toda = true; m->inc_ult_nos = -1;
        inc_medidas = false;
    } else if (m->recascata) {      /* as mesmas regras, a árvore mudou (motor_dom_atributo, motor_dom_texto) */
        if (m->inc_desligado || !dom_inc_estilo(m)) {   /* D488: só o marcado, se se pode */
            unsigned t_casc = tempo_ms();
            has_resto = 200000;
            estilizar_tudo(m, m->raiz);
            normalizar(m, m->raiz);
            has_resto = 200000;
            estilizar_tudo(m, m->raiz);
            dom_limpar_marcas(m->raiz);
            m->faixa_toda = true; m->inc_ult_nos = -1;
            inc_medidas = false;
            if (diag_css < 30) { diag_css++; registrar("cipo: css recascada completa %u ms\n", tempo_ms() - t_casc); }
        } else m->inc_ult_nos = dom_inc_nos;
        m->ger_estilo++;
        trans_detetar(m, m->ms_anim);
    } else { m->faixa_toda = true; inc_medidas = false; }
    m->recascata = false;
    /* as animações entram no estilo antes do layout e da pintura */
    if (m->tick_ativo && m->n_anims) anim_aplicar(m, m->ms_anim);
    /* as transições em curso também entram no estilo antes do layout */
    if (m->n_trans) { bool geom = false; trans_aplicar(m, m->ms_anim, &geom); }
    /* D488: as medidas intrínsecas do que não mudou valem se a largura, os recursos e as animações são os mesmos */
    {
        int sig = m->n_imgs * 7 + m->n_faces;
        for (int i = 0; i < m->n_imgs; i++) if (img_tem(&m->imgs[i]) || m->imgs[i].svg) sig += i + 1;
        for (int i = 0; i < m->n_faces; i++) if (m->faces[i].f) sig += 1000 + i;
        if (sig != m->ult_sig || largura != m->ult_larg || m->n_trans || (m->tick_ativo && m->n_anims) || m->inc_desligado) inc_medidas = false;
        m->ult_sig = sig; m->ult_larg = largura;
        m->inc_medidas = 0;
        dom_limpar_layout(m, inc_medidas);
        m->frag_atual = NULL;   /* D681: ningún nodo tiene ya frags: los bloques se reusan desde el primero */
        m->inc_ult_medidas = m->inc_medidas;
    }
    m->n_alvos = 0;
    n_itens = 0;
    m->raiz->e.display = D_BLOCK;
    layout_no(m->raiz, largura, largura, -1);
    /* fundo da página: o do html, ou o do body */
    m->fundo = 0xFFFFFF;
    for (no_m *c = m->raiz->filho; c; c = c->prox) {
        if (c->texto || !igual(c->tag, "html")) continue;
        if (c->e.fundo) m->fundo = c->e.fundo & 0xFFFFFF;
        else for (no_m *b = c->filho; b; b = b->prox) if (!b->texto && igual(b->tag, "body") && b->e.fundo) m->fundo = b->e.fundo & 0xFFFFFF;
    }
    construir_cmds(m, largura, altura_tela);
    if (m->faixa_toda) { m->n_sujos = 0; m->faixa_toda = false; m->faixa_y0 = 0; m->faixa_y1 = INF; }
    else dom_faixa_calcular(m);     /* D488: a franja da página que mudou */
    int h = m->raiz->a;
    for (int i = 0; i < m->n_cmds; i++) {
        cmd_t *c = &m->cmds[i];
        if (c->cam) continue;   /* fixed/sticky não aumentam a página */
        int fim = c->y + c->a;
        if (c->cy1 < fim) fim = c->cy1;
        if (fim > h && fim < INF / 2) h = fim;
    }
    m->altura = h;
    return h;
}

/* ---------------------------------------------------------------- pintura */

static uint32_t misturar(uint32_t fundo, uint32_t cor)
{
    uint32_t a = cor >> 24;
    if (a >= 250) return cor & 0xFFFFFF;
    uint32_t r = ((cor >> 16 & 255) * a + (fundo >> 16 & 255) * (255 - a)) / 255;
    uint32_t g = ((cor >> 8 & 255) * a + (fundo >> 8 & 255) * (255 - a)) / 255;
    uint32_t b = ((cor & 255) * a + (fundo & 255) * (255 - a)) / 255;
    return (r << 16) | (g << 8) | b;
}

typedef struct { uint32_t *px; int larg, passo, y0, a; int c0, c1, c2, c3; } alvo_px_t;

static inline void ponto(alvo_px_t *t, int x, int y, uint32_t cor)
{
    if (x < t->c0 || x >= t->c2 || y < t->c1 || y >= t->c3) return;
    t->px[(y - t->y0) * t->passo + x] = (cor >> 24) >= 250 ? cor & 0xFFFFFF : misturar(t->px[(y - t->y0) * t->passo + x], cor);
}

/* recuo de um canto arredondado na linha dy (0 = topo) para raio r */
/* recuo horizontal de um canto arredondado na linha d (0 = borda) para raio r */
static int recuo(int d, int r)
{
    int k = r - d, s = 0;
    while ((s + 1) * (s + 1) + k * k <= r * r) s++;
    return r - s;
}

static void ret(alvo_px_t *t, int x, int y, int l, int a, uint32_t cor, int raio)
{
    if (raio * 2 > l) raio = l / 2;
    if (raio * 2 > a) raio = a / 2;
    int ya = y < t->c1 ? t->c1 : y, yb = y + a > t->c3 ? t->c3 : y + a;
    for (int yy = ya; yy < yb; yy++) {
        int r = 0;
        if (raio > 0) { int dy = yy - y, db = y + a - 1 - yy, d = dy < db ? dy : db; if (d < raio) r = recuo(d, raio); }
        int xa = x + r, xb = x + l - r;
        if (xa < t->c0) xa = t->c0;
        if (xb > t->c2) xb = t->c2;
        uint32_t *lin = t->px + (yy - t->y0) * t->passo;
        if ((cor >> 24) >= 250) { uint32_t c = cor & 0xFFFFFF; for (int xx = xa; xx < xb; xx++) lin[xx] = c; }
        else for (int xx = xa; xx < xb; xx++) lin[xx] = misturar(lin[xx], cor);
    }
}

static char maiuscula(char c)
{
    uint8_t u = (uint8_t)c;
    if (u >= 'a' && u <= 'z') return (char)(u - 32);
    if (u >= 0xE0 && u <= 0xFE && u != 0xF7) return (char)(u - 32);
    return c;
}

/* quadrilátero convexo (1/16 px) com antialias horizontal */
static void poly_px(alvo_px_t *t, const cmd_t *c)
{
    static uint16_t cob[4096];
    int y0 = c->y > t->c1 ? c->y : t->c1, y1 = c->y + c->a < t->c3 ? c->y + c->a : t->c3;
    int bx0 = c->x, bl = c->l + 2;
    if (bl > 4096 || bl <= 0) return;
    uint32_t al = c->cor >> 24 ? c->cor >> 24 : 255, rgb = c->cor & 0xFFFFFF;
    for (int y = y0; y < y1; y++) {
        memset(cob, 0, (size_t)bl * sizeof cob[0]);
        for (int sub = 0; sub < 4; sub++) {   /* 4 sub-linhas por pixel */
            int yc = y * 16 + 2 + sub * 4, xl = 1 << 30, xr = -(1 << 30);
            for (int k = 0; k < 4; k++) {
                int k1 = (k + 1) & 3, ya = c->py4[k], yb = c->py4[k1];
                if (ya == yb) continue;
                int lo = ya < yb ? ya : yb, hi = ya < yb ? yb : ya;
                if (yc < lo || yc >= hi) continue;
                int x = c->px4[k] + (c->px4[k1] - c->px4[k]) * (yc - ya) / (yb - ya);
                if (x < xl) xl = x;
                if (x > xr) xr = x;
            }
            if (xl >= xr) continue;
            for (int X = xl >> 4; X <= (xr - 1) >> 4; X++) {
                int a0 = X * 16 > xl ? X * 16 : xl, a1 = X * 16 + 16 < xr ? X * 16 + 16 : xr;
                int i = X - bx0;
                if (a1 > a0 && i >= 0 && i < bl) cob[i] = (uint16_t)(cob[i] + (a1 - a0));
            }
        }
        for (int i = 0; i < bl; i++) {
            if (!cob[i]) continue;
            uint32_t k = al * (cob[i] > 64 ? 64u : cob[i]) / 64;
            if (k) ponto(t, bx0 + i, y, (k << 24) | rgb);
        }
    }
}

/* texto com fonte da web: glifos com antialias, avanço em 1/64 px */
/* Bordas como no navegador: cada lado é um trapézio (os cantos se dividem na
 * diagonal proporcional às larguras, o que faz os "triângulos de CSS"), com
 * cantos arredondados (anel entre a curva de fora e a de dentro) e antialias
 * por 16 amostras nos pixels da borda. Em 1/8 de pixel, sem ponto flutuante. */
static bool dentro_arred(int X, int Y, int x0, int y0, int x1, int y1, int rx, int ry)
{
    if (X < x0 || X >= x1 || Y < y0 || Y >= y1) return false;
    if (rx <= 0 || ry <= 0) return true;
    int cx = X < x0 + rx ? x0 + rx : X >= x1 - rx ? x1 - rx : X, cy = Y < y0 + ry ? y0 + ry : Y >= y1 - ry ? y1 - ry : Y;
    if (cx == X || cy == Y) return true;
    int64_t dx = X - cx, dy = Y - cy;
    return dx * dx * ry * ry + dy * dy * rx * rx <= (int64_t)rx * rx * ry * ry;
}
/* ¿Este píxel de un borde dashed/dotted/double cae en un hueco? along = posición a lo largo del lado,
 * across = distancia al exterior de la caja (D489). */
static bool borda_hueco(int estilo, int along, int across, int bw)
{
    if (estilo == 1) { int on = bw * 3 < 3 ? 3 : bw * 3; return (along % (2 * on)) >= on; }
    if (estilo == 2) { int on = bw < 1 ? 1 : bw; return (along % (2 * on)) >= on; }
    if (estilo == 3 && bw >= 3) { int tercio = bw / 3; return across >= tercio && across < bw - tercio; }
    return false;
}

static void borda_px(alvo_px_t *t, cmd_t *c)
{
    int l = c->l, a = c->a, r = c->raio;
    if (l <= 0 || a <= 0) return;
    if (r * 2 > l) r = l / 2;
    if (r * 2 > a) r = a / 2;
    int bw[4] = { c->bw[0], c->bw[1], c->bw[2], c->bw[3] };   /* cima, direita, baixo, esquerda */
    int L = l * 8, A = a * 8, R8 = r * 8;
    int ix0 = bw[3] * 8, iy0 = bw[0] * 8, ix1 = L - bw[1] * 8, iy1 = A - bw[2] * 8;
    int rxi = R8 - bw[3] * 8 > R8 - bw[1] * 8 ? R8 - bw[3] * 8 : R8 - bw[1] * 8, ryi = R8 - bw[0] * 8 > R8 - bw[2] * 8 ? R8 - bw[0] * 8 : R8 - bw[2] * 8;
    int fx = bw[3] > r ? bw[3] : r, fd = bw[1] > r ? bw[1] : r, fy = bw[0] > r ? bw[0] : r, fb = bw[2] > r ? bw[2] : r;
    int ya = c->y < t->c1 ? t->c1 : c->y, yb = c->y + a > t->c3 ? t->c3 : c->y + a;
    for (int yy = ya; yy < yb; yy++) {
        int yr = yy - c->y;
        bool linha_toda = yr < fy || yr >= a - fb;
        if (!linha_toda) {      /* D271: fora das linhas dos cantos, os lados são pixels inteiros (sem subamostrar) */
            if (c->bc[3] >> 24) for (int xr = 0; xr < bw[3] && xr < l; xr++) { int xm = c->x + xr; if (xm >= t->c0 && xm < t->c2 && !borda_hueco(c->bst[3], yr, xr, bw[3])) ponto(t, xm, yy, c->bc[3]); }
            if (c->bc[1] >> 24) for (int xr = l - bw[1] > bw[3] ? l - bw[1] : bw[3]; xr < l; xr++) { int xm = c->x + xr; if (xm >= t->c0 && xm < t->c2 && !borda_hueco(c->bst[1], yr, l - 1 - xr, bw[1])) ponto(t, xm, yy, c->bc[1]); }
            continue;
        }
        for (int xr = 0; xr < l; xr++) {
            if (!linha_toda && xr >= fx && xr < l - fd) { xr = l - fd - 1; continue; }   /* miolo: pula para a borda direita */
            if (xr >= fx && xr < l - fd) {
                /* D271: nas faixas de cima e de baixo, fora das colunas dos cantos, o pixel é todo do lado de
                 * cima, todo do de baixo ou do miolo: não é preciso subamostrar (as sombras são muitos anéis) */
                int lado = yr < bw[0] ? 0 : yr >= a - bw[2] ? 2 : -1;
                if (lado < 0) { xr = l - fd - 1; continue; }
                int xm = c->x + xr;
                if (xm >= t->c0 && xm < t->c2 && (c->bc[lado] >> 24) && !borda_hueco(c->bst[lado], xr, lado == 0 ? yr : a - 1 - yr, bw[lado])) ponto(t, xm, yy, c->bc[lado]);
                continue;
            }
            int xx = c->x + xr;
            if (xx < t->c0 || xx >= t->c2) continue;
            int cob[4] = { 0, 0, 0, 0 };
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 4; i++) {
                    int X = xr * 8 + 2 * i + 1, Y = yr * 8 + 2 * j + 1;
                    if (!dentro_arred(X, Y, 0, 0, L, A, R8, R8)) continue;
                    if (ix1 > ix0 && iy1 > iy0 && dentro_arred(X, Y, ix0, iy0, ix1, iy1, rxi, ryi)) continue;
                    /* lado cuja distância relativa (d / largura) é a menor */
                    int lado = -1; int64_t num = 0, den = 1;
                    int d[4] = { Y, L - X, A - Y, X };
                    for (int s2 = 0; s2 < 4; s2++) {
                        if (!bw[s2]) continue;
                        if (lado < 0 || (int64_t)d[s2] * den < num * bw[s2]) { lado = s2; num = d[s2]; den = bw[s2]; }
                    }
                    if (lado >= 0) cob[lado]++;
                }
            /* dois lados da mesma cor que se encontram num canto contam juntos (senão a junta fica translúcida) */
            for (int s2 = 0; s2 < 3; s2++) for (int s3 = s2 + 1; s3 < 4; s3++) if (cob[s2] && cob[s3] && c->bc[s2] == c->bc[s3]) { cob[s2] += cob[s3]; cob[s3] = 0; }
            for (int s2 = 0; s2 < 4; s2++) {
                if (!cob[s2]) continue;
                uint32_t k = c->bc[s2];
                unsigned al = (k >> 24) * (unsigned)cob[s2] / 16;
                if (al) ponto(t, xx, yy, (al << 24) | (k & 0xFFFFFF));
            }
        }
    }
}

static void texto_ttf(alvo_px_t *t, cmd_t *c)
{
    fonte_t *f = c->fo;
    int px = c->tam < 4 ? 4 : c->tam;
    int asc = fonte_ascendente(f, px), des = fonte_descendente(f, px), tot = asc + des;
    int base = c->y + (tot > 0 ? (px * asc + tot / 2) / tot : px * 4 / 5);
    int x64 = c->x * 64;
    int op = (c->fil.ativo && c->fil.tem_opac) ? c->fil.opac : 255;   /* a opacidade do filtro */
    estilo_t e; memset(&e, 0, sizeof e); e.maiusc = (uint8_t)c->raio;
    for (int i = 0; i < c->nt;) {
        uint32_t ch;
        i += prox_car(&e, c->t, i, c->nt, &ch);
        int x = (x64 + 32) >> 6;
        x64 += fonte_avanco(f, ch, px) + c->ls64;
        if (ch == ' ' || ch == 0xA0 || x > t->c2) continue;
        int l, a, ox, oy;
        const uint8_t *g = fonte_glifo(f, ch, px, &l, &a, &ox, &oy);
        if (!g || x + ox + l < t->c0) continue;
        for (int yy = 0; yy < a; yy++) {
            int py = base + oy + yy;
            if (py < t->c1 || py >= t->c3) continue;
            const uint8_t *lin = g + yy * l;
            for (int xx = 0; xx < l; xx++) if (lin[xx] > 8) ponto(t, x + ox + xx, py, ((uint32_t)(lin[xx] * op / 255) << 24) | (c->cor & 0xFFFFFF));
        }
    }
    uint32_t cd = c->bc[0] ? c->bc[0] : 0xFF000000u | (c->cor & 0xFFFFFF);      /* text-decoration-color */
    if (c->sublinha & 1) ret(t, c->x, base + px / 10 + 1, c->l, px >= 24 ? 2 : 1, cd, 0);
    if (c->sublinha & 2) ret(t, c->x, base - asc / 3, c->l, 1, cd, 0);
}

static void texto_px(alvo_px_t *t, cmd_t *c)
{
    if (c->fo) { texto_ttf(t, c); return; }
    int tam = c->tam < 6 ? 6 : c->tam;
    int lw = (tam + 1) / 2, lh = tam;
    int x = c->x, x64 = c->x * 64;
    bool negrito = c->peso && tam >= 10;
    int op = (c->fil.ativo && c->fil.tem_opac) ? c->fil.opac : 255;   /* a opacidade do filtro */
    estilo_t es; memset(&es, 0, sizeof es); es.maiusc = (uint8_t)c->raio;
    for (int i = 0; i < c->nt; x64 += lw * 64 + c->ls64, x = (x64 + 32) >> 6) {
        uint32_t cp;
        i += prox_car(&es, c->t, i, c->nt, &cp);
        if (cp == ' ' || cp == 0xA0 || cp == 0x200B || cp == 0xFEFF) continue;
        if (cp > 0xFF) {   /* a fonte do sistema só tem Latin-1: caixa vazia, como qualquer navegador sem glifo */
            if (x + lw >= t->c0 && x < t->c2) {
                uint32_t k = (uint32_t)(0x90 * op / 255) << 24 | (c->cor & 0xFFFFFF);
                ret(t, x + 1, c->y + tam / 5, lw - 2 > 1 ? lw - 2 : 1, 1, k, 0);
                ret(t, x + 1, c->y + tam * 4 / 5, lw - 2 > 1 ? lw - 2 : 1, 1, k, 0);
                ret(t, x + 1, c->y + tam / 5, 1, tam * 3 / 5, k, 0);
                ret(t, x + (lw - 2 > 1 ? lw - 2 : 1), c->y + tam / 5, 1, tam * 3 / 5, k, 0);
            }
            continue;
        }
        uint8_t ch = (uint8_t)cp;
        if (x + lw < t->c0 || x >= t->c2) continue;
        const unsigned char *g = fonte_sagui[ch];
        if (lw < 8 || lh < 16) {   /* redução: cobertura do retângulo de origem vira transparência */
            for (int yy = 0; yy < lh; yy++) {
                int py = c->y + yy;
                if (py < t->c1 || py >= t->c3) continue;
                int sy0 = yy * 16 / lh, sy1 = (yy + 1) * 16 / lh;
                if (sy1 <= sy0) sy1 = sy0 + 1;
                int inc = c->italico ? (lh - yy) / 4 - lh / 8 : 0;
                for (int xx = 0; xx < lw; xx++) {
                    int sx0 = xx * 8 / lw, sx1 = (xx + 1) * 8 / lw;
                    if (sx1 <= sx0) sx1 = sx0 + 1;
                    int on = 0, tot = 0;
                    for (int sy = sy0; sy < sy1; sy++) for (int sx = sx0; sx < sx1; sx++) { tot++; if (g[sy] & (0x80 >> sx)) on++; }
                    if (!on) continue;
                    int al = on * 255 / tot;
                    if (negrito) al = al * 3 / 2 > 255 ? 255 : al * 3 / 2;
                    al = al * op / 255;
                    if (al < 40) continue;
                    ponto(t, x + xx + inc, py, ((uint32_t)al << 24) | (c->cor & 0xFFFFFF));
                }
            }
            continue;
        }
        for (int yy = 0; yy < lh; yy++) {
            int py = c->y + yy;
            if (py < t->c1 || py >= t->c3) continue;
            uint8_t lin = g[yy * 16 / lh];
            if (!lin) continue;
            int inc = c->italico ? (lh - yy) / 4 - lh / 8 : 0;
            for (int xx = 0; xx < lw; xx++) {
                int bx = xx * 8 / lw;
                if (lin & (0x80 >> bx)) {
                    uint32_t al = (uint32_t)op << 24;
                    ponto(t, x + xx + inc, py, al | (c->cor & 0xFFFFFF));
                    if (negrito) ponto(t, x + xx + inc + 1, py, al | (c->cor & 0xFFFFFF));
                }
            }
        }
    }
    if (c->sublinha & 1) ret(t, c->x, c->y + tam * 7 / 8, c->l, tam >= 24 ? 2 : 1, 0xFF000000u | (c->cor & 0xFFFFFF), 0);
    if (c->sublinha & 2) ret(t, c->x, c->y + tam / 2, c->l, 1, 0xFF000000u | (c->cor & 0xFFFFFF), 0);
}

/* Desfoque por caixa (aproximação do filter: blur): uma passagem horizontal
 * e outra vertical sobre a região do elemento, com o raio em px. A região
 * é a da caixa pintada mais o raio (o desfoque alarga para fora). */
static void aplicar_blur(uint32_t *px, int larg, int passo, int y0, int alt, int X, int Y, int L, int A, int r)
{
    if (r <= 0 || L <= 0 || A <= 0) return;
    int x0 = X - r, x1 = X + L + r;
    int ry0 = Y - r, ry1 = Y + A + r;
    if (x0 < 0) x0 = 0;
    if (x1 > larg) x1 = larg;
    if (ry0 < y0) ry0 = y0;
    if (ry1 > y0 + alt) ry1 = y0 + alt;
    int w = x1 - x0, h = ry1 - ry0;
    if (w <= 0 || h <= 0) return;
    uint32_t *a = aloca((size_t)w * (size_t)h * 4);
    uint32_t *b = aloca((size_t)w * (size_t)h * 4);
    if (!a || !b) { if (a) libera(a); if (b) libera(b); return; }
    for (int j = 0; j < h; j++) memcpy(a + (size_t)j * w, px + (size_t)(ry0 - y0 + j) * passo + x0, (size_t)w * 4);
    int n = 2 * r + 1;
    /* horizontal */
    for (int j = 0; j < h; j++) {
        uint32_t *lin = a + (size_t)j * w, *lo = b + (size_t)j * w;
        int sr = 0, sg = 0, sb = 0;
        for (int k = -r; k <= r; k++) {
            int x = k < 0 ? 0 : (k >= w ? w - 1 : k);
            uint32_t p = lin[x];
            sr += (int)((p >> 16) & 255); sg += (int)((p >> 8) & 255); sb += (int)(p & 255);
        }
        for (int x = 0; x < w; x++) {
            lo[x] = (uint32_t)(((sr / n) << 16) | ((sg / n) << 8) | (sb / n));
            int sai = x - r < 0 ? 0 : x - r;
            int entra = x + r + 1 >= w ? w - 1 : x + r + 1;
            uint32_t ps = lin[sai], pe = lin[entra];
            sr -= (int)((ps >> 16) & 255); sg -= (int)((ps >> 8) & 255); sb -= (int)(ps & 255);
            sr += (int)((pe >> 16) & 255); sg += (int)((pe >> 8) & 255); sb += (int)(pe & 255);
        }
    }
    /* vertical */
    for (int x = 0; x < w; x++) {
        int sr = 0, sg = 0, sb = 0;
        for (int k = -r; k <= r; k++) {
            int j = k < 0 ? 0 : (k >= h ? h - 1 : k);
            uint32_t p = b[(size_t)j * w + x];
            sr += (int)((p >> 16) & 255); sg += (int)((p >> 8) & 255); sb += (int)(p & 255);
        }
        for (int j = 0; j < h; j++) {
            a[(size_t)j * w + x] = (uint32_t)(((sr / n) << 16) | ((sg / n) << 8) | (sb / n));
            int sai = j - r < 0 ? 0 : j - r;
            int entra = j + r + 1 >= h ? h - 1 : j + r + 1;
            uint32_t ps = b[(size_t)sai * w + x], pe = b[(size_t)entra * w + x];
            sr -= (int)((ps >> 16) & 255); sg -= (int)((ps >> 8) & 255); sb -= (int)(ps & 255);
            sr += (int)((pe >> 16) & 255); sg += (int)((pe >> 8) & 255); sb += (int)(pe & 255);
        }
    }
    for (int j = 0; j < h; j++) memcpy(px + (size_t)(ry0 - y0 + j) * passo + x0, a + (size_t)j * w, (size_t)w * 4);
    libera(a);
    libera(b);
}

void motor_pintar(motor_t *m, uint32_t *px, int larg, int passo, int y, int a)
{
    alvo_px_t t = { px, larg, passo, y, a, 0, y, larg, y + a };
    for (int yy = 0; yy < a; yy++) { uint32_t *l = px + yy * passo; for (int xx = 0; xx < larg; xx++) l[xx] = m->fundo; }
    /* fixed e sticky seguem a rolagem da página, não o y da faixa que se pinta (D271): quem pinta
     * em faixas diz a rolagem antes, com motor_rolagem; quem pinta de uma vez não precisa */
    int rol = m->rol_def ? m->rolagem : y;
    if (!m->rol_def) m->rolagem = y;
    uint32_t *grupos[8]; int ng = 0;
    for (int i = 0; i < m->n_cmds; i++) {
        cmd_t cc = m->cmds[i], *c = &cc;
        /* opacidade de grupo: guarda o que já está pintado; no fim, mistura o grupo pintado com isso */
        if (c->tipo == C_GRUPO) {
            uint32_t *g = ng < 8 ? aloca((size_t)larg * (size_t)a * 4) : NULL;
            if (g) for (int yy = 0; yy < a; yy++) memcpy(g + yy * larg, px + yy * passo, (size_t)larg * 4);
            if (ng < 8) grupos[ng] = g;
            ng++;
            continue;
        }
        if (c->tipo == C_GRUPO_FIM) {
            if (!ng) continue;
            ng--;
            uint32_t *g = ng < 8 ? grupos[ng] : NULL;
            if (!g) continue;
            uint32_t al = c->alfa;
            for (int yy = 0; yy < a; yy++) {
                uint32_t *d = px + yy * passo, *o = g + yy * larg;
                for (int xx = 0; xx < larg; xx++) if (d[xx] != o[xx]) d[xx] = misturar(o[xx], (al << 24) | (d[xx] & 0xFFFFFF));
            }
            libera(g);
            continue;
        }
        if (c->cam) {
            int d = desloc_camada(m, c->cam, rol);
            c->y += d;
            if (c->cy0 > -INF / 2) c->cy0 += d;
            if (c->cy1 < INF / 2) c->cy1 += d;
        }
        if (c->y >= y + a || c->y + c->a + 4 <= y) continue;
        t.c0 = c->cx0 > 0 ? c->cx0 : 0; t.c1 = c->cy0 > y ? c->cy0 : y;
        t.c2 = c->cx1 < larg ? c->cx1 : larg; t.c3 = c->cy1 < y + a ? c->cy1 : y + a;
        if (t.c0 >= t.c2 || t.c1 >= t.c3) continue;
        /* o filtro CSS entra aqui: as cores do fundo, da borda e do texto */
        if (c->fil.ativo) {
            if (c->tipo == C_BORDA) { for (int k = 0; k < 4; k++) c->bc[k] = filtro_cor(c->bc[k], &c->fil); }
            else if (c->tipo != C_GRUPO && c->tipo != C_GRUPO_FIM && c->tipo != C_BLUR && c->tipo != C_GRAD)
                c->cor = filtro_cor(c->cor, &c->fil);
        }
        switch (c->tipo) {
        case C_BLUR: aplicar_blur(px, larg, passo, y, a, c->x, c->y, c->l, c->a, c->raio); break;
        case C_RET: ret(&t, c->x, c->y, c->l, c->a, c->cor, c->raio); break;
        case C_BORDA: borda_px(&t, c); break;
        case C_TEXTO: texto_px(&t, c); break;
        case C_POLY: poly_px(&t, c); break;
        case C_GRAD: {
            const grad_m *G = c->grad;
            int raio = c->raio;
            if (raio * 2 > c->l) raio = c->l / 2;
            if (raio * 2 > c->a) raio = c->a / 2;
            int ya = c->y < t.c1 ? t.c1 : c->y, yb = c->y + c->a > t.c3 ? t.c3 : c->y + c->a;
            for (int yy = ya; yy < yb; yy++) {
                int r = 0;
                if (raio > 0) { int dy = yy - c->y, db = c->y + c->a - 1 - yy, dd = dy < db ? dy : db; if (dd < raio) r = recuo(dd, raio); }
                int xa = c->x + r, xb = c->x + c->l - r;
                if (xa < t.c0) xa = t.c0;
                if (xb > t.c2) xb = t.c2;
                uint32_t *lin = px + (yy - y) * passo;
                int py = yy - c->y;
                /* linear: t é afim em x; começo da linha por muldiv e passo constante (sem divisão de 64 bits) */
                int64_t acc = 0, passo16 = 0;
                if (!G->radial) {
                    int A0 = 2 * (xa - c->x) + 1 - c->l, B = 2 * py + 1 - c->a;
                    acc = ((int64_t)(muldiv(A0, G->dx, 2 * G->len) + muldiv(B, G->dy, 2 * G->len) + 32768)) << 16;
                    passo16 = muldiv(G->dx, 65536, G->len);
                }
                for (int xx = xa; xx < xb; xx++) {
                    int pxl = xx - c->x, tt;
                    if (!G->radial) { tt = (int)(acc >> 16); acc += passo16; }
                    else {
                        int64_t ddx = 2 * (pxl - G->cx) + 1, ddy = 2 * (py - G->cy) + 1;   /* x2 */
                        u64 q = (u64)(ddx * ddx) * (u64)G->ry * G->ry + (u64)(ddy * ddy) * (u64)G->rx * G->rx;
                        uint32_t sq = isqrt64(q);   /* x2 * rx * ry */
                        tt = muldiv((int)(sq >> 1), 65536, G->rx * G->ry);
                    }
                    uint32_t cor = grad_cor(G, tt);
                    if ((cor >> 24) >= 250) lin[xx] = cor & 0xFFFFFF;
                    else if (cor >> 24) lin[xx] = misturar(lin[xx], cor);
                }
            }
            break;
        }
        case C_TEXTOR: {
            /* rasteriza o texto reto em cobertura (branco sobre preto) e amostra pela inversa */
            int ol = c->ol, oa = c->oa;
            if (ol <= 0 || oa <= 0 || ol > 4000 || oa > 1000) break;
            uint32_t *buf = aloca((size_t)ol * (size_t)oa * 4);
            if (!buf) break;
            memset(buf, 0, (size_t)ol * (size_t)oa * 4);
            cmd_t r = *c;
            r.tipo = C_TEXTO; r.x = 0; r.y = 0; r.l = c->px4[2]; r.a = c->px4[3]; r.cor = 0xFFFFFF;
            alvo_px_t tb = { buf, ol, ol, 0, oa, 0, 0, ol, oa };
            texto_px(&tb, &r);
            int ya = c->y < t.c1 ? t.c1 : c->y, yb = c->y + c->a > t.c3 ? t.c3 : c->y + c->a;
            int xa = c->x < t.c0 ? t.c0 : c->x, xb = c->x + c->l > t.c2 ? t.c2 : c->x + c->l;
            for (int yy = ya; yy < yb; yy++) {
                for (int xx = xa; xx < xb; xx++) {
                    int sx = xx - c->q[4], sy = yy - c->q[5];
                    int u = (int)(((int64_t)c->q[0] * sx + (int64_t)c->q[2] * sy) >> 16) + c->bw[0];
                    int v = (int)(((int64_t)c->q[1] * sx + (int64_t)c->q[3] * sy) >> 16) + c->bw[1];
                    if (u < 0 || v < 0 || u >= ol || v >= oa) continue;
                    uint32_t cob = (buf[v * ol + u] >> 8) & 255;
                    if (cob) ponto(&t, xx, yy, (cob << 24) | (c->cor & 0xFFFFFF));
                }
            }
            libera(buf);
            break;
        }
        case C_MASK: {
            imagem_m *im = &m->imgs[c->img];
            if (!img_garantir(im) || c->l <= 0 || c->a <= 0) break;
            uint32_t ca = c->cor >> 24 ? c->cor >> 24 : 255, rgb = c->cor & 0xFFFFFF;
            int ya = c->y < t.c1 ? t.c1 : c->y, yb = c->y + c->a > t.c3 ? t.c3 : c->y + c->a;
            int xa = c->x < t.c0 ? t.c0 : c->x, xb = c->x + c->l > t.c2 ? t.c2 : c->x + c->l;
            for (int yy = ya; yy < yb; yy++) {
                const uint32_t *src = im->px + ((yy - c->y) * im->a / c->a) * im->l;
                for (int xx = xa; xx < xb; xx++) {
                    uint32_t p = src[(xx - c->x) * im->l / c->l], al;
                    if (im->alfa) al = p >> 24;
                    else { uint32_t lum = (((p >> 16) & 255) * 3 + ((p >> 8) & 255) * 6 + (p & 255)) / 10; al = 255 - lum; }   /* composta no branco: escuro = opaco */
                    al = al * ca / 255;
                    if (al) ponto(&t, xx, yy, (al << 24) | rgb);
                }
            }
            break;
        }
        case C_IMGR: {
            imagem_m *im = &m->imgs[c->img];
            if (!img_garantir(im) || c->ol <= 0 || c->oa <= 0) break;
            int ya = c->y < t.c1 ? t.c1 : c->y, yb = c->y + c->a > t.c3 ? t.c3 : c->y + c->a;
            int xa = c->x < t.c0 ? t.c0 : c->x, xb = c->x + c->l > t.c2 ? t.c2 : c->x + c->l;
            for (int yy = ya; yy < yb; yy++) {
                uint32_t *d = px + (yy - y) * passo;
                for (int xx = xa; xx < xb; xx++) {
                    int sx = xx - c->q[4], sy = yy - c->q[5];
                    int u = (int)(((int64_t)c->q[0] * sx + (int64_t)c->q[2] * sy) >> 16) + c->bw[0];
                    int v = (int)(((int64_t)c->q[1] * sx + (int64_t)c->q[3] * sy) >> 16) + c->bw[1];
                    if (u < 0 || v < 0 || u >= c->ol || v >= c->oa) continue;
                    uint32_t p = im->px[(v * im->a / c->oa) * im->l + u * im->l / c->ol];
                    if (!im->alfa) { d[xx] = p & 0xFFFFFF; continue; }
                    uint32_t al = p >> 24;
                    if (al) d[xx] = al >= 250 ? p & 0xFFFFFF : misturar(d[xx], p);
                }
            }
            break;
        }
        case C_TELA: {
            int tl = 0, ta = 0;
            int bx = c->x, by = c->y, bl = c->l, ba = c->a;   /* la caja donde va el cuadro */
            const uint32_t *tp;
            if (c->peso == 'V') {   /* <video> (D276): el cuadro se ajusta a la caja sin deformarlo */
                tp = m->g.video ? m->g.video(m->imgs[c->img].url + 6, (int)c->cor, c->x, c->y, c->l, c->a, &tl, &ta) : NULL;
                if (tp && tl > 0 && ta > 0 && c->l > 0 && c->a > 0) {
                    if ((long)tl * c->a > (long)ta * c->l) { bl = c->l; ba = (int)((long)ta * c->l / tl); }
                    else { ba = c->a; bl = (int)((long)tl * c->a / ta); }
                    if (bl < 1) bl = 1;
                    if (ba < 1) ba = 1;
                    bx = c->x + (c->l - bl) / 2;
                    by = c->y + (c->a - ba) / 2;
                }
            } else tp = m->g.tela ? m->g.tela(c->img, &tl, &ta) : NULL;
            if (!tp || tl <= 0 || ta <= 0 || bl <= 0 || ba <= 0) break;
            int ya = by < t.c1 ? t.c1 : by, yb = by + ba > t.c3 ? t.c3 : by + ba;
            int xa = bx < t.c0 ? t.c0 : bx, xb = bx + bl > t.c2 ? t.c2 : bx + bl;
            for (int yy = ya; yy < yb; yy++) {
                const uint32_t *src = tp + ((yy - by) * ta / ba) * tl;
                uint32_t *d = px + (yy - y) * passo;
                for (int xx = xa; xx < xb; xx++) {
                    uint32_t p = src[(xx - bx) * tl / bl];
                    uint32_t al = p >> 24;
                    if (al) d[xx] = al >= 250 ? p & 0xFFFFFF : misturar(d[xx], p);
                }
            }
            break;
        }
        case C_IMG: {
            imagem_m *im = &m->imgs[c->img];
            if (!img_garantir(im) || c->l <= 0 || c->a <= 0) break;
            /* peso: bit 0 ladrilha em x, bit 1 em y (background-repeat); o recorte limita */
            bool tx = c->peso & 1, ty = (c->peso & 2) != 0;
            int ya = ty ? t.c1 : (c->y < t.c1 ? t.c1 : c->y), yb = ty ? t.c3 : (c->y + c->a > t.c3 ? t.c3 : c->y + c->a);
            int xa = tx ? t.c0 : (c->x < t.c0 ? t.c0 : c->x), xb = tx ? t.c2 : (c->x + c->l > t.c2 ? t.c2 : c->x + c->l);
            for (int yy = ya; yy < yb; yy++) {
                int vy = yy - c->y;
                if (ty) { vy %= c->a; if (vy < 0) vy += c->a; }
                const uint32_t *src = im->px + (vy * im->a / c->a) * im->l;
                uint32_t *d = px + (yy - y) * passo;
                for (int xx = xa; xx < xb; xx++) {
                    int vx = xx - c->x;
                    if (tx) { vx %= c->l; if (vx < 0) vx += c->l; }
                    uint32_t p = src[vx * im->l / c->l];
                    if (!im->alfa) { d[xx] = p & 0xFFFFFF; continue; }   /* JPEG/PNG já vêm compostos sobre branco */
                    uint32_t al = p >> 24;
                    if (al) d[xx] = al >= 250 ? p & 0xFFFFFF : misturar(d[xx], p);
                }
            }
            break;
        }
        default: break;
        }
    }
}

/* true si algún comando sigue la rodadura (fixed/sticky): entonces la página no se puede
 * desplazar copiando lo ya pintado (D441). */
bool motor_tem_camadas(motor_t *m)
{
    if (!m) return false;
    for (int i = 0; i < m->n_cmds; i++) if (m->cmds[i].cam) return true;
    return false;
}

void motor_rolagem(motor_t *m, int y)
{
    if (m) { m->rolagem = y; m->rol_def = true; }
}

/* Avança ou define o relógio do motor. Devolve true se algo mudou e a página
 * precisa de ser repintada (por exemplo, uma animação mudou de estado).
 * Os milissegundos são desde o início e têm de crescer. O relógio é de quem
 * chama: o motor não tem relógio próprio. */
bool motor_tick(motor_t *m, unsigned ms)
{
    if (!m) return false;
    m->ms_anim = ms;
    m->tick_ativo = true;
    if (!m->raiz) return false;
    bool mudou = false;
    if (m->n_anims && anim_aplicar(m, ms)) mudou = true;
    if (m->n_trans) {
        bool geom = false;
        if (trans_aplicar(m, ms, &geom)) {
            mudou = true;
            if (geom && m->vw > 0) {
                /* a caixa mudou de tamanho: o layout tem de se refazer */
                motor_layout(m, m->vw, m->vh);
                return true;
            }
        }
    }
    if (mudou) anim_cmds(m);   /* as cores dos comandos acompanham o estilo novo */
    return mudou;
}

const motor_alvo_t *motor_alvo(motor_t *m, int x, int y)
{
    regiao_t *melhor = NULL;
    for (int i = m->n_regs - 1; i >= 0; i--) {
        regiao_t *r = &m->regs[i];
        int ry = r->y + desloc_camada(m, r->cam, m->rolagem);
        if (x >= r->x && x < r->x + r->l && y >= ry && y < ry + r->a && x >= r->cl[0] && x < r->cl[2] && y >= r->cl[1] && y < r->cl[3] && r->alvo < m->n_alvos && (!melhor || cmp_ordem(r->ctx, r->b, r->seq, melhor->ctx, melhor->b, melhor->seq) > 0)) melhor = r;
    }
    if (!melhor) return NULL;
    motor_alvo_t *a = &m->alvos[melhor->alvo];
    a->rx = melhor->x; a->ry = melhor->y + desloc_camada(m, melhor->cam, m->rolagem);
    return a;
}

/* ---- bloques con overflow que se desplazan (D489) ---- */
static bool rol_cabe(rolavel_t *r, int x, int y)
{
    return x >= r->x && x < r->x + r->l && y >= r->y && y < r->y + r->a && x >= r->cl[0] && x < r->cl[2] && y >= r->cl[1] && y < r->cl[3];
}
static void rol_refazer(motor_t *m) { if (m->raiz) construir_cmds(m, m->vw, m->vh); }

/* La rueda sobre (x, y) de la página: desplaza el bloque desplazable más interno que pueda moverse
 * hacia donde se pide (dx, dy en píxeles, positivo = derecha/abajo). false = ninguno: la página sube. */
bool motor_rolar_caixa(motor_t *m, int x, int y, int dx, int dy)
{
    for (int i = 0; i < m->n_rols; i++) {      /* los hijos se anotan antes que sus padres: primero el más interno */
        rolavel_t *r = &m->rols[i];
        if (!rol_cabe(r, x, y)) continue;
        no_m *n = r->n;
        int ny = n->rol_y, nx = n->rol_x;
        if (dy && n->e.ovy >= 2) { ny += dy; if (ny < 0) ny = 0; if (ny > n->rmax_y) ny = n->rmax_y; }
        if (dx && n->e.ovx >= 2) { nx += dx; if (nx < 0) nx = 0; if (nx > n->rmax_x) nx = n->rmax_x; }
        if (ny == n->rol_y && nx == n->rol_x) continue;      /* ya está en el tope: le toca al de fuera */
        n->rol_y = ny; n->rol_x = nx;
        rol_refazer(m);
        return true;
    }
    return false;
}

/* Un clic sobre una barra: en el pulgar empieza el arrastre; en el carril salta una página. */
bool motor_barra_pulsar(motor_t *m, int x, int y)
{
    m->arr_n = -1;
    for (int i = 0; i < m->n_rols; i++) {
        rolavel_t *r = &m->rols[i];
        if (!rol_cabe(r, x, y)) continue;
        no_m *n = r->n;
        if (r->bv && x >= r->x + r->l - BARRA_L) {
            if (y >= r->tv0 && y < r->tv1) { m->arr_n = i; m->arr_v = true; m->arr_p0 = y - r->tv0; return true; }
            n->rol_y += y < r->tv0 ? -r->a : r->a;
            if (n->rol_y < 0) n->rol_y = 0;
            if (n->rol_y > n->rmax_y) n->rol_y = n->rmax_y;
            rol_refazer(m);
            return true;
        }
        if (r->bh && y >= r->y + r->a - BARRA_L) {
            if (x >= r->th0 && x < r->th1) { m->arr_n = i; m->arr_v = false; m->arr_p0 = x - r->th0; return true; }
            n->rol_x += x < r->th0 ? -r->l : r->l;
            if (n->rol_x < 0) n->rol_x = 0;
            if (n->rol_x > n->rmax_x) n->rol_x = n->rmax_x;
            rol_refazer(m);
            return true;
        }
    }
    return false;
}

bool motor_barra_arrastando(motor_t *m) { return m->arr_n >= 0 && m->arr_n < m->n_rols; }

/* El puntero se mueve con el pulgar agarrado: el desplazamiento sale de dónde está el puntero. */
void motor_barra_mover(motor_t *m, int x, int y)
{
    if (!motor_barra_arrastando(m)) return;
    rolavel_t *r = &m->rols[m->arr_n];
    no_m *n = r->n;
    if (m->arr_v) {
        int ta = r->a - (r->bh ? BARRA_L : 0), th = r->tv1 - r->tv0, libre = ta - th;
        if (libre <= 0) return;
        int pos = y - m->arr_p0 - r->y;
        if (pos < 0) pos = 0;
        if (pos > libre) pos = libre;
        n->rol_y = (int)((int64_t)pos * n->rmax_y / libre);
    } else {
        int ta = r->l - (r->bv ? BARRA_L : 0), tw = r->th1 - r->th0, libre = ta - tw;
        if (libre <= 0) return;
        int pos = x - m->arr_p0 - r->x;
        if (pos < 0) pos = 0;
        if (pos > libre) pos = libre;
        n->rol_x = (int)((int64_t)pos * n->rmax_x / libre);
    }
    /* el pulgar cambia de sitio al rehacer: se guarda el índice del mismo bloque */
    no_m *quien = n;
    rol_refazer(m);
    m->arr_n = -1;
    for (int i = 0; i < m->n_rols; i++) if (m->rols[i].n == quien) { m->arr_n = i; break; }
}
void motor_barra_soltar(motor_t *m) { m->arr_n = -1; }

/* Para las pruebas y el JavaScript (scrollTop/scrollLeft): el desplazamiento del bloque en (x, y). */
bool motor_caixa_rolagem(motor_t *m, int x, int y, int *rx, int *ry, int *mx, int *my)
{
    for (int i = 0; i < m->n_rols; i++) {
        rolavel_t *r = &m->rols[i];
        if (!rol_cabe(r, x, y)) continue;
        *rx = r->n->rol_x; *ry = r->n->rol_y; *mx = r->n->rmax_x; *my = r->n->rmax_y;
        return true;
    }
    return false;
}

const char *motor_titulo(motor_t *m) { return m->titulo; }
uint32_t motor_fundo(motor_t *m) { return m->fundo; }
void motor_numeros(motor_t *m, int *nos, int *cmds, int *imgs)
{
    *nos = m->qtd_nos; *cmds = m->n_cmds;
    int k = 0;
    for (int i = 0; i < m->n_imgs; i++) if (img_tem(&m->imgs[i])) k++;
    *imgs = k;
}

/* ================================================================ o DOM (D160)
 *
 * A pagina tambem e vista pelo JavaScript: a arvore de nos (etiqueta,
 * atributos, texto, pai e filhos). O navegador (o Cipo) transforma esta lista
 * no texto que o ponte do QuickJS recebe.
 */

/* Os nos gerados (::before, ::after, os blocos anonimos) nao sao elementos:
 * o navegador nao os mostra ao script, como um ::before. Marcam-se com o
 * identificador -1, para nao repetirem o identificador de outro no (D161). */
static void dom_gerado(no_m *n)
{
    n->dom = -1;
    n->ordem_doc = -1;
}

/* O pai de um no no DOM: salta os nos gerados, que nao sao elementos (D161). */
static no_m *dom_pai(no_m *n)
{
    no_m *p = n->pai;
    while (p && p->dom < 0) p = p->pai;
    return p;
}

/* Recolhe a arvore, em ordem de documento (a mesma em que os nos foram
 * criados, por isso os identificadores sao seguidos). */
static int dom_coleta(no_m *n, motor_dom_no_t *lista, int max, int k)
{
    for (; n; n = n->prox) {
        if (n->dom < 0) {   /* no gerado: nao e elemento, mas os filhos sao */
            if (n->filho) k = dom_coleta(n->filho, lista, max, k);
            continue;
        }
        if (k >= max) return k;
        motor_dom_no_t *e = &lista[k];
        memset(e, 0, sizeof *e);
        e->id = n->dom;
        no_m *p = dom_pai(n);
        e->pai = p ? p->dom : -1;
        if (n->texto) {
            e->tag = "#texto";
            e->texto = n->t ? n->t : "";
        } else {
            e->tag = n->tag;
            e->id_attr = n->id;
            e->classe = n->classe;
            int na = 0;
            for (atr_t *a = n->atr; a && na < MOTOR_DOM_ATR; a = a->prox) {
                e->atr_nome[na] = a->nome;
                e->atr_valor[na] = a->valor ? a->valor : "";
                na++;
            }
            e->n_atr = na;
        }
        k++;
        if (n->filho) k = dom_coleta(n->filho, lista, max, k);
    }
    return k;
}

int motor_dom_lista(motor_t *m, motor_dom_no_t *lista, int max)
{
    if (!m || !m->raiz || !lista || max <= 0) return 0;
    return dom_coleta(m->raiz, lista, max, 0);
}

int motor_dom_corpo(motor_t *m)
{
    return (m && m->corpo) ? m->corpo->dom : -1;
}

int motor_dom_documento(motor_t *m)
{
    if (!m || !m->raiz) return -1;
    for (no_m *c = m->raiz->filho; c; c = c->prox)
        if (!c->texto && igual(c->tag, "html")) return c->dom;
    return m->raiz->dom;
}

/* Marca o elemento como tendo um tratador de clique do JavaScript. O alvo do
 * rato é criado no proximo layout (o Cipo volta a maquetar a pagina). */
/* O JavaScript muda um atributo de um elemento (D271): class, style, hidden, id...
 * valor NULL tira o atributo. O texto vem em Latin-1, como o HTML. Vale no próximo
 * motor_layout (a cascata corre outra vez). */
bool motor_dom_atributo(motor_t *m, int dom, const char *nome, const char *valor)
{
    if (!m || !m->raiz || dom < 0 || !nome || !nome[0]) return false;
    no_m *n = dom_no(m, dom);     /* D488: pela tabela, e também os nós soltos */
    if (!n || n->texto) return false;
    atr_t *ant = NULL, *a = n->atr;
    for (; a; ant = a, a = a->prox) if (igual(a->nome, nome)) break;
    char *v = valor ? m_dup(m, valor, (int)tam_texto(valor)) : NULL;
    if (valor && !v) return false;
    if (!valor) { if (a) { if (ant) ant->prox = a->prox; else n->atr = a->prox; } }
    else if (a) a->valor = v;
    else {
        a = m_novo(m, sizeof(atr_t));
        if (!a) return false;
        a->nome = m_dup(m, nome, (int)tam_texto(nome)); a->valor = v;
        if (!a->nome) return false;
        a->prox = n->atr; n->atr = a;
    }
    if (igual(nome, "id")) n->id = v;
    else if (igual(nome, "class")) n->classe = v;
    if (igual(nome, "src") && igual(n->tag, "img")) { mo = m; n->img = valor && valor[0] ? url_img(m, valor) : -1; }
    /* D488: o estilo de dentro pode depender do atributo (.aberto li); com + ou ~, o dos irmãos seguintes também */
    if (igual(nome, "style") && !(valor && strstr_m(valor, "--"))) dom_marcar(m, n, SJ_PROPRIO);   /* com variáveis CSS, o de dentro também */
    else {
        dom_marcar(m, n, SJ_ARVORE);
        if (m->css_irmao) for (no_m *q = n->prox; q; q = q->prox) if (!q->texto && !q->pseudo) q->sujo |= SJ_ARVORE;
    }
    m->recascata = true;
    return true;
}

/* O JavaScript troca o conteúdo de um elemento por um texto (textContent = ...). */
bool motor_dom_texto(motor_t *m, int dom, const char *txt)
{
    if (!m || !m->raiz || dom < 0 || !txt) return false;
    no_m *n = dom_no(m, dom);
    if (!n || n->texto || n == m->raiz) return false;
    if (dom_na_pagina(m, n)) dom_raiz_suja(m, n);
    if (m->foco) for (no_m *q = m->foco; q; q = q->pai) if (q == n) { m->foco = NULL; break; }
    n->filho = n->ult = NULL; n->ps[0] = n->ps[1] = NULL; n->frags = n->frags_fim = NULL;
    int nt = (int)tam_texto(txt);
    if (nt > 0) {
        no_m *c = m_novo(m, sizeof(no_m));
        if (!c) return false;
        c->img = -1; c->alvo = -1; c->max_c = c->min_c = -1; c->bg_img = -1; c->mask_img = -1;
        c->texto = 1; copia_texto(c->tag, "#texto", sizeof c->tag);
        c->t = m_dup(m, txt, nt); c->nt = c->t ? nt : 0;
        c->ordem_doc = n->ordem_doc; c->dom = -1;
        c->pai = n; n->filho = n->ult = c;
    }
    dom_marcar(m, n, SJ_ARVORE);
    m->recascata = true;
    return true;
}

bool motor_marcar_clique(motor_t *m, int dom)
{
    if (!m || !m->raiz || dom < 0) return false;
    for (no_m *n = m->raiz; n; n = proximo_no(n))
        if (n->dom == dom) { n->js_clique = 1; return true; }
    return false;
}

#ifdef MOTOR_HOST
static void dump(no_m *n, int prof, int ox, int oy, int max_prof)
{
    for (; n; n = n->prox) {
        if (n->texto || n->e.display == D_NONE) continue;
        int x = ox + n->x, y = oy + n->y;
        if (fora_do_fluxo(n)) { x = n->x; y = n->y; }
        if (n->l || n->a || n->filho)
            fprintf(stderr, "%*s%s.%.30s d%d p%d f%d [%d,%d %dx%d]\n", prof * 2, "", n->tag, n->classe ? n->classe : "", n->e.display, n->e.position, n->e.flutua, x, y, n->l, n->a);
        if (getenv("FRAGS") && n->frags) for (frag_t *f = n->frags; f; f = f->prox) fprintf(stderr, "%*s  ~ [%d,%d] %.*s\n", prof * 2, "", x + f->x, y + f->y, f->nt > 20 ? 20 : f->nt, f->t);
        if (prof < max_prof) dump(n->filho, prof + 1, x, y, max_prof);
    }
}
void motor_dump(motor_t *m, int max_prof) { dump(m->raiz, 0, 0, 0, max_prof); }
#endif
#ifdef MOTOR_HOST
void motor_dump_cmds(motor_t *m, int y0, int y1)
{
    for (int i = 0; i < m->n_cmds; i++) {
        cmd_t *c = &m->cmds[i];
        if (c->y + c->a < y0 || c->y > y1) continue;
        fprintf(stderr, "cmd %d t%d [%d,%d %dx%d] cor %08x clip[%d,%d,%d,%d] %.*s\n", i, c->tipo, c->x, c->y, c->l, c->a, c->cor, c->cx0, c->cy0, c->cx1, c->cy1, c->tipo == C_TEXTO ? (c->nt > 30 ? 30 : c->nt) : 0, c->t ? c->t : "");
    }
}
#endif

int motor_links(motor_t *m)
{
    int k = 0;
    for (int i = 0; i < m->n_alvos; i++) if (m->alvos[i].tipo == MA_LINK) k++;
    return k;
}

/* Zoom de la página en % (25..500). Vale para el motor_layout siguiente: vuelve a leer las hojas. */
void motor_zoom(motor_t *m, int pct)
{
    if (pct < 25) pct = 25;
    if (pct > 500) pct = 500;
    m->zoom = pct;
}
int motor_zoom_atual(motor_t *m) { return m->zoom ? m->zoom : 100; }

void motor_sem_esconder(motor_t *m, bool sim) { m->sem_esconder = sim; largura_regras = -1; m->n_regras = 0; }

/* ------------------------------------------------- foco e digitação */

static atr_t *atr_valor(motor_t *m, no_m *n)
{
    for (atr_t *a = n->atr; a; a = a->prox) if (igual(a->nome, "value")) return a;
    atr_t *a = m_novo(m, (int)sizeof(atr_t));
    if (!a) return NULL;
    a->nome = m_dup(m, "value", 5);
    a->valor = (char *)"";
    a->prox = n->atr; n->atr = a;
    return a;
}

void motor_foco(motor_t *m, const motor_alvo_t *a)
{
    no_m *n = a && a->tipo == MA_CAMPO ? (no_m *)a->no : NULL;
    if (n && !(igual(n->tag, "input") || igual(n->tag, "textarea"))) n = NULL;
    m->foco = n;
    if (!n) return;
    atr_t *v = atr_valor(m, n);
    if (!v) { m->foco = NULL; return; }
    const char *atual = igual(n->tag, "textarea") && !atributo_m(n, "value") && n->filho && n->filho->texto ? n->filho->t : v->valor;
    if (atual != m->foco_val) copia_texto(m->foco_val, atual, sizeof m->foco_val);
    v->valor = m->foco_val;
}
bool motor_tem_foco(motor_t *m) { return m && m->foco; }
const char *motor_foco_valor(motor_t *m) { return m->foco ? m->foco_val : ""; }
void motor_foco_definir(motor_t *m, const char *v)
{
    if (!m->foco) return;
    if (v != m->foco_val) copia_texto(m->foco_val, v, sizeof m->foco_val);
    atr_t *a = atr_valor(m, m->foco);
    if (a) a->valor = m->foco_val;
}
int motor_foco_campo(motor_t *m)
{
    const char *c = m->foco ? atributo_m(m->foco, "data-sagui-campo") : NULL;
    return c ? texto_para_int(c) : -1;
}
static no_m *achar_campo(no_m *n, const char *id)
{
    for (; n; n = n->prox) {
        if (n->texto) continue;
        const char *c = atributo_m(n, "data-sagui-campo");
        if (c && igual(c, id)) return n;
        no_m *r = achar_campo(n->filho, id);
        if (r) return r;
    }
    return NULL;
}
bool motor_focar_campo(motor_t *m, int campo)
{
    char id[16];
    formatar_texto(id, sizeof id, "%d", campo);
    no_m *n = m->raiz ? achar_campo(m->raiz->filho, id) : NULL;
    if (!n) { m->foco = NULL; return false; }
    motor_alvo_t a; memset(&a, 0, sizeof a);
    a.tipo = MA_CAMPO; a.no = n;
    motor_foco(m, &a);
    return true;
}

/* Codifica para application/x-www-form-urlencoded (UTF-8). */
static int form_cod(char *d, int k, int max, const char *t)
{
    static const char hexa[] = "0123456789ABCDEF";
    for (; *t && k < max - 4; t++) {
        uint8_t c = (uint8_t)*t;
        if (c == ' ') d[k++] = '+';
        else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '*') d[k++] = (char)c;
        else { d[k++] = '%'; d[k++] = hexa[c >> 4]; d[k++] = hexa[c & 15]; }
    }
    d[k] = 0;
    return k;
}

/* Envio do formulário (HTML, "constructing the entry list"): campos com nome,
 * fora os desabilitados, botões, arquivos e caixas desmarcadas. */
bool motor_envio(motor_t *m, const motor_alvo_t *quem, char *url, int max)
{
    no_m *de = quem && quem->no ? (no_m *)quem->no : m->foco;
    no_m *sub = quem && quem->tipo == MA_BOTAO ? (no_m *)quem->no : NULL;   /* o botão que enviou entra com nome=valor */
    no_m *f = de ? de->pai : NULL;
    while (f && !igual(f->tag, "form")) f = f->pai;
    if (!f) return false;   /* campo fora de formulário: Enter não envia nada */
    const char *ac = atributo_m(f, "action");
    char u[600];
    mo = m;
    juntar(m->url, ac && ac[0] ? ac : m->url, u, sizeof u);
    int k = 0;
    for (; u[k] && u[k] != '?' && u[k] != '#' && k < max - 2; k++) url[k] = u[k];
    url[k++] = '?'; url[k] = 0;
    int ini = k;
    no_m *pilha[64]; int np = 0;
    no_m *q = f ? f->filho : de;
    while (q || np) {
        if (!q) { q = pilha[--np]->prox; continue; }
        if (!q->texto && (igual(q->tag, "input") || igual(q->tag, "textarea") || igual(q->tag, "select"))) {
            const char *nm = atributo_m(q, "name"), *t = atributo_m(q, "type");
            bool pula = !nm || !nm[0] || atributo_m(q, "disabled") ||
                        (q != sub && t && (igual(t, "submit") || igual(t, "button") || igual(t, "reset") || igual(t, "image") || igual(t, "file"))) ||
                        (t && (igual(t, "checkbox") || igual(t, "radio")) && !atributo_m(q, "checked"));
            if (!pula) {
                const char *v = NULL;
                if (igual(q->tag, "select")) {
                    no_m *o = NULL;
                    for (no_m *c = q->filho; c; c = c->prox) if (!c->texto && igual(c->tag, "option")) { if (!o || atributo_m(c, "selected")) o = c; }
                    if (o) { v = atributo_m(o, "value"); if (!v && o->filho && o->filho->texto) v = o->filho->t; }
                } else if (igual(q->tag, "textarea") && q != m->foco) v = q->filho && q->filho->texto ? q->filho->t : "";
                else v = atributo_m(q, "value");
                if (!v) v = (t && (igual(t, "checkbox") || igual(t, "radio"))) ? "on" : q == sub ? "Enviar" : "";
                if (k > ini && k < max - 2) url[k++] = '&';
                k = form_cod(url, k, max, nm);
                if (k < max - 2) url[k++] = '=';
                k = form_cod(url, k, max, v);
            }
        }
        if (f && !q->texto && q->filho && np < 64) { pilha[np++] = q; q = q->filho; continue; }
        q = f ? q->prox : NULL;
    }
    url[k] = 0;
    return true;
}

/* Cómo se envía el formulario de quem: método (en mayúsculas), enctype y la dirección de la acción
 * completa (con su query), que motor_envio recorta para el GET (D487). */
bool motor_envio_modo(motor_t *m, const motor_alvo_t *quem, char *metodo, int mmax, char *enctype, int emax, char *acao, int amax)
{
    no_m *de = quem && quem->no ? (no_m *)quem->no : m->foco;
    no_m *f = de ? de->pai : NULL;
    while (f && !igual(f->tag, "form")) f = f->pai;
    if (!f) return false;
    const char *mt = atributo_m(f, "method"), *en = atributo_m(f, "enctype"), *ac = atributo_m(f, "action");
    if (quem && quem->tipo == MA_BOTAO && quem->no) {   /* formmethod/formenctype/formaction del botón */
        no_m *bt = (no_m *)quem->no;
        const char *x;
        if ((x = atributo_m(bt, "formmethod"))) mt = x;
        if ((x = atributo_m(bt, "formenctype"))) en = x;
        if ((x = atributo_m(bt, "formaction"))) ac = x;
    }
    int k = 0;
    for (; mt && mt[k] && k < mmax - 1; k++) metodo[k] = (mt[k] >= 'a' && mt[k] <= 'z') ? (char)(mt[k] - 32) : mt[k];
    if (!k) { copia_texto(metodo, "GET", (size_t)mmax); k = 3; } else metodo[k] = 0;
    copia_texto(enctype, en ? en : "application/x-www-form-urlencoded", (size_t)emax);
    mo = m;
    juntar(m->url, ac && ac[0] ? ac : m->url, acao, amax);
    return true;
}

bool motor_envio_campo(motor_t *m, int campo, char *url, int max)
{
    char id[16];
    formatar_texto(id, sizeof id, "%d", campo);
    no_m *n = m->raiz ? achar_campo(m->raiz->filho, id) : NULL;
    if (!n) return false;
    motor_alvo_t a; memset(&a, 0, sizeof a);
    const char *t = atributo_m(n, "type");
    a.tipo = igual(n->tag, "button") || (t && (igual(t, "submit") || igual(t, "image"))) ? MA_BOTAO : MA_CAMPO;
    a.no = n;
    return motor_envio(m, &a, url, max);
}

/* ------------------------------------------------- caixas para o JavaScript
 * Por elemento marcado com data-sagui-n=k (a serialização do JS marca todos):
 * 16 inteiros: x, y, largura, altura (caixa da borda, coordenadas da página),
 * bordas (4), paddings (4), largura e altura do conteúdo rolável, exibido (0/1),
 * reservado. Elemento sem caixa (display:none) fica com zeros. */
static void extensao(no_m *n, int *dir, int *baixo)
{
    for (no_m *c = n->filho; c; c = c->prox) {
        if (c->texto || !c->pintado) continue;
        if (c->ax + c->l > *dir) *dir = c->ax + c->l;
        if (c->ay + c->a > *baixo) *baixo = c->ay + c->a;
        if (!c->e.corta) extensao(c, dir, baixo);
    }
    for (struct frag *f = n->frags; f; f = f->prox) {
        if (n->ax + f->x + f->l > *dir) *dir = n->ax + f->x + f->l;
        if (n->ay + f->y + f->a > *baixo) *baixo = n->ay + f->y + f->a;
    }
}
static void exportar_no(no_m *n, int *d, int max)
{
    for (; n; n = n->prox) {
        if (n->texto) continue;
        const char *k = atributo_m(n, "data-sagui-n");
        int i = k ? texto_para_int(k) : -1;
        if (i >= 0 && i < max) {
            int *o = d + i * 16;
            memset(o, 0, 16 * sizeof(int));
            if (n->pintado) {
                o[0] = n->ax; o[1] = n->ay; o[2] = n->l; o[3] = n->a;
                for (int j = 0; j < 4; j++) { o[4 + j] = n->bl[j]; o[8 + j] = n->pl[j]; }
                int dir = n->ax + n->l - n->bl[1], baixo = n->ay + n->a - n->bl[2];
                extensao(n, &dir, &baixo);
                o[12] = dir - n->ax - n->bl[3] + n->pl[1];   /* inclui o padding do fim */
                o[13] = baixo - n->ay - n->bl[0] + n->pl[2];
                if (o[12] < n->l - n->bl[1] - n->bl[3]) o[12] = n->l - n->bl[1] - n->bl[3];
                if (o[13] < n->a - n->bl[0] - n->bl[2]) o[13] = n->a - n->bl[0] - n->bl[2];
                o[14] = 1;
            }
        }
        exportar_no(n->filho, d, max);
    }
}
int motor_caixas(motor_t *m, int *d, int max)
{
    memset(d, 0, (size_t)max * 16 * sizeof(int));
    if (m->raiz) exportar_no(m->raiz, d, max);
    return max;
}

/* Valor computado de uma propriedade (getComputedStyle) do elemento k, como texto. */
static no_m *achar_n(no_m *n, const char *k)
{
    for (; n; n = n->prox) {
        if (n->texto) continue;
        const char *v = atributo_m(n, "data-sagui-n");
        if (v && igual(v, k)) return n;
        no_m *r = achar_n(n->filho, k);
        if (r) return r;
    }
    return NULL;
}
static void cor_txt(uint32_t c, char *o, int max)
{
    unsigned a = c >> 24;
    if (a == 255 || a == 0) formatar_texto(o, (size_t)max, a ? "rgb(%u, %u, %u)" : "rgba(%u, %u, %u, 0)", (c >> 16) & 255, (c >> 8) & 255, c & 255);
    else {
        unsigned mil = (a * 1000 + 127) / 255;
        formatar_texto(o, (size_t)max, "rgba(%u, %u, %u, 0.%03u)", (c >> 16) & 255, (c >> 8) & 255, c & 255, mil > 999 ? 999 : mil);
        int k = (int)tam_texto(o) - 1;
        while (o[k - 1] == '0') { o[k - 1] = ')'; o[k] = 0; k--; }
    }
}
static bool estilo_no_m(motor_t *m, no_m *n, const char *prop, char *o, int max);
bool motor_estilo_de(motor_t *m, int k, const char *prop, char *o, int max)
{
    char id[16]; formatar_texto(id, sizeof id, "%d", k);
    no_m *n = m->raiz ? achar_n(m->raiz, id) : NULL;
    o[0] = 0;
    if (!n) return false;
    return estilo_no_m(m, n, prop, o, max);
}

/* D488: o mesmo, por nó (motor_dom_estilo) */
static bool estilo_no_m(motor_t *m, no_m *n, const char *prop, char *o, int max)
{
    o[0] = 0;
    estilo_t *e = &n->e;
    static const char *const disp[] = { "inline", "block", "none", "flex", "inline-block", "inline-flex", "grid", "table", "table-row", "table-cell" };
    #define PX(v) formatar_texto(o, (size_t)max, "%dpx", (int)(v))
    if (igual(prop, "display")) {
        const char *d = "block";
        switch (e->display) {
        case D_INLINE: d = "inline"; break; case D_NONE: d = "none"; break; case D_FLEX: d = "flex"; break;
        case D_IBLOCK: d = "inline-block"; break; case D_IFLEX: d = "inline-flex"; break; case D_GRID: d = "grid"; break;
        case D_TABLE: d = "table"; break; case D_CELL: d = "table-cell"; break; case D_LIST: d = "list-item"; break;
        case D_CONTENTS: d = "contents"; break; default: d = "block"; break;
        }
        (void)disp;
        copia_texto(o, d, (size_t)max);
    } else if (igual(prop, "position")) copia_texto(o, e->position == P_RELATIVE ? "relative" : e->position == P_ABSOLUTE ? "absolute" : e->position == P_FIXED ? "fixed" : e->position == P_STICKY ? "sticky" : "static", (size_t)max);
    else if (igual(prop, "visibility")) copia_texto(o, e->visivel ? "hidden" : "visible", (size_t)max);
    else if (igual(prop, "opacity")) { if (e->opaco0) copia_texto(o, "0", (size_t)max); else if (e->opac == 255) copia_texto(o, "1", (size_t)max); else formatar_texto(o, (size_t)max, "0.%02d", e->opac * 100 / 255); }
    else if (igual(prop, "width")) PX(n->l - n->bl[1] - n->bl[3] - n->pl[1] - n->pl[3]);
    else if (igual(prop, "height")) PX(n->a - n->bl[0] - n->bl[2] - n->pl[0] - n->pl[2]);
    else if (igual(prop, "padding-top")) PX(n->pl[0]); else if (igual(prop, "padding-right")) PX(n->pl[1]);
    else if (igual(prop, "padding-bottom")) PX(n->pl[2]); else if (igual(prop, "padding-left")) PX(n->pl[3]);
    else if (igual(prop, "border-top-width")) PX(n->bl[0]); else if (igual(prop, "border-right-width")) PX(n->bl[1]);
    else if (igual(prop, "border-bottom-width")) PX(n->bl[2]); else if (igual(prop, "border-left-width")) PX(n->bl[3]);
    else if (igual(prop, "margin-top")) PX(n->mt); else if (igual(prop, "margin-right")) PX(n->mr);
    else if (igual(prop, "margin-bottom")) PX(n->mb); else if (igual(prop, "margin-left")) PX(n->ml);
    else if (igual(prop, "font-size")) PX(e->tam);
    else if (igual(prop, "font-weight")) formatar_texto(o, (size_t)max, "%d", e->pesonum ? e->pesonum : 400);
    else if (igual(prop, "font-stretch")) formatar_texto(o, (size_t)max, "%d%%", (e->largura ? e->largura : 1000) / 10);
    else if (igual(prop, "font-style")) copia_texto(o, e->italico ? "italic" : "normal", (size_t)max);
    else if (igual(prop, "line-height")) { if (e->linha.u == U_AUTO) copia_texto(o, "normal", (size_t)max); else PX(altura_linha(e)); }
    else if (igual(prop, "color")) cor_txt(0xFF000000u | e->cor, o, max);
    else if (igual(prop, "background-color")) cor_txt(e->fundo, o, max);
    else if (igual(prop, "z-index")) { if (e->z_def) formatar_texto(o, (size_t)max, "%d", e->z); else copia_texto(o, "auto", (size_t)max); }
    else if (igual(prop, "overflow") || igual(prop, "overflow-x") || igual(prop, "overflow-y")) copia_texto(o, e->corta ? "hidden" : "visible", (size_t)max);
    else if (igual(prop, "transform")) copia_texto(o, e->tf_txt ? e->tf_txt : "none", (size_t)max);
    else if (igual(prop, "font-family")) copia_texto(o, e->fam >= 0 && e->fam < m->n_fams ? m->fams[e->fam] : "sans-serif", (size_t)max);
    else if (igual(prop, "box-sizing")) copia_texto(o, e->caixa_borda ? "border-box" : "content-box", (size_t)max);
    else if (igual(prop, "filter")) copia_texto(o, e->filtro ? e->filtro : "none", (size_t)max);
    else if (igual(prop, "animation-name")) copia_texto(o, e->an_nome ? e->an_nome : "none", (size_t)max);
    else return false;
    #undef PX
    return true;
}

/* Fonte de uma família do @font-face pelo nome (para o canvas): o mesmo
 * casamento das faces; se a escolhida ainda não chegou, baixa agora. */
fonte_t *motor_fonte_nomeada(motor_t *m, const char *familia, int peso, int italico, int largura)
{
    int f = -1;
    for (int k = 0; k < m->n_fams; k++) {
        const char *a = m->fams[k], *b = familia;
        while (*a && *b && ((*a | 32) == (*b | 32))) { a++; b++; }
        if (!*a && !*b) { f = k; break; }
    }
    if (f < 0) return NULL;
    estilo_t e; memset(&e, 0, sizeof e);
    estilo_inicial(&e, NULL);
    e.fam = (int8_t)f; e.pesonum = (uint16_t)(peso > 0 ? peso : 400); e.peso = e.pesonum >= 600; e.italico = (uint8_t)!!italico;
    e.largura = (uint16_t)(largura > 0 ? largura : 1000);
    motor_t *antes = mo; mo = m;
    fonte_t *r = fonte_de_web(&e);
    for (int volta = 0; !r && volta < 3; volta++) {
        bool algum = false;
        for (int i = 0; i < m->n_faces; i++)
            if (m->faces[i].quer && !m->faces[i].tentou) { m->faces[i].tentou = 1; m->faces[i].f = fonte_da_url(m, m->faces[i].url, m->fams[m->faces[i].fam]); algum = true; }
        if (!algum) break;
        r = fonte_de_web(&e);
    }
    mo = antes;
    return r;
}

/* D488: o DOM mutável e o remaquetado incremental */
#include "motor_dom.h"
