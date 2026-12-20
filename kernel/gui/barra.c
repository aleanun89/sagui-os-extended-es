// SPDX-License-Identifier: GPL-2.0-or-later
/* barra.c - la barra de tareas: botón Inicio, botones de las tareas, bandeja y reloj (D065, D361).
 *
 * De serie va arriba y con 24 píxeles: de izquierda a derecha, el botón Inicio con el sagui, un
 * botón por ventana abierta, la bandeja y, pegado a la derecha, el reloj. D361: se puede poner
 * abajo, cambiar su altura y el tamaño de los iconos, ocultar sola, agrupar las ventanas de un
 * programa, enseñar solo iconos, elegir qué lleva la bandeja y el reloj, y cambiar su tema de
 * color; el estilo del menú Inicio también se elige (inicio.c dibuja los estilos de columnas).
 * Todo se dibuja en coordenadas locales de la barra (0 = su borde de arriba): barra_desenhar
 * recibe una superficie desplazada, y solo los puntos de entrada convierten de/hacia la pantalla.
 * El nombre y la versión del sistema ya no salen aquí: están en «Acerca de».
 *
 * Los botones de las tareas siguen el orden de creación de las ventanas (no el de
 * apilamiento), para no cambiar de lugar en cada clic. Cuando no caben,
 * se estrechan hasta TAREFA_MIN; por debajo de eso las que sobran van al menú del
 * botón "»". La ventana con el foco tiene el botón resaltado; las minimizadas, un
 * botón "apagado". Los diálogos (JAN_DIALOGO) no tienen botón.
 *
 * Nada aquí guarda punteros a ventanas: la barra pide la lista a janelas.c
 * (janelas_da_barra) y actúa por el id. En cada tic, una "firma" de la lista
 * dice si algo cambió; sólo entonces se ensucia la franja de la barra. El reloj
 * ensucia sólo su propio rectángulo, una vez por minuto (o cuando cambian la zona o la hora).
 * Muestra la hora local de la zona del sistema (D080): el cambio al horario
 * de verano aparece solo, sin reiniciar. */
#include "aparencia.h"
#include "cristal.h"
#include "gui.h"
#include "bootinfo.h"   /* D617: cabecalho_boot (¿disco instalado?) */
#include "idioma.h"
#include "arte.h"
#include "audio.h"
#include "bateria.h"
#include "bateria_conv.h"
#include "console.h"
#include "mouse.h"
#include "processo.h"
#include "relogio.h"
#include "rede.h"
#include "wifi.h"
#include "tunel.h"
#include "sensores.h"
#include "sistema.h"
#include "teclado.h"
#include "texto.h"
#include "versao.h"
#include "montagem.h"
#include "memoria.h"
#include "video.h"
#include "telas.h"
#include "vfs.h"
#include "permisos.h"

#define BARRA_ALT_PADRAO 24
#define BOTAO_Y     3
#define BOTAO_A     (g.alt - 6)
#define TEXTO_Y     ((g.alt - 16) / 2)            /* el texto de 16 píxeles, centrado (4 con 24) */
#define INICIO_X    2
#define INICIO_L    (g.inicio_l)
#define TAREFAS_X0  (INICIO_X + INICIO_L + 6)
#define TAREFA_MAX  (cfg[BC_ROTULOS] == 1 ? g.ic + 12 : 170)
#define TAREFA_MIN  (cfg[BC_ROTULOS] == 1 ? g.ic + 12 : 72)   /* ícono y unas 5 letras del título */
#define ESPACO      4      /* entre un botón y otro */
#define MAIS_L      24     /* el botón "»" con las tareas que no caben */
#define MAX_TAREFAS 32

/* D361: los colores salen del tema elegido (tema_atualizar los calcula al dibujar). */
static struct {
    uint32_t barra, tarefa, borda, foco, minimizada, min_borda, min_texto, texto, texto_foco, ico;
} tm = { 0x18202A, 0x2C3A46, 0x3E4E5C, 0x4A5E70, 0x1E2730, 0x34404C, 0x8A96A2, 0xD8DEE4, 0xFFFFFF, 0xD8DEE4 };

#define COR_BARRA        (tm.barra)
#define COR_LINHA        aparencia_acento()   /* D112: color de acento elegido */
#define COR_INICIO       aparencia_acento()
#define COR_INICIO_ABERTO aparencia_escurecer(aparencia_acento(), 25)
#define COR_TAREFA       (tm.tarefa)
#define COR_TAREFA_BORDA (tm.borda)
#define COR_FOCO         (tm.foco)
#define COR_FOCO_MARCA   0xFFDF4A
#define COR_MINIMIZADA   (tm.minimizada)
#define COR_MIN_BORDA    (tm.min_borda)
#define COR_MIN_TEXTO    (tm.min_texto)

/* ------------------------------------------------------------ ajustes (D361) */

static const uint8_t cfg_padrao[BC_N] = {
    [BC_POSICION] = BC_POS_ARRIBA, [BC_ALTURA] = BARRA_ALT_PADRAO, [BC_AUTOOCULTAR] = 0, [BC_RELOJ] = 1, [BC_FECHA] = 0,
    [BC_SEGUNDOS] = 0, [BC_BAND_VOL] = 1, [BC_BAND_RED] = 1, [BC_BAND_TEMP] = 1, [BC_BAND_BAT] = 1, [BC_AGRUPAR] = 0,
    [BC_ROTULOS] = 0, [BC_ICONOS] = 0, [BC_INICIO_TXT] = 0, [BC_TEMA] = 0, [BC_MENU] = BC_MENU_SAGUI, [BC_BUSCADOR] = 1,
    [BC_TRANSLUCIDO] = 1, [BC_RECIENTES] = 1, [BC_NUSADOS] = 5, [BC_ICONOS_MENU] = 1, [BC_ANIM_INICIO] = 1, [BC_TODOS_VISTA] = 1,
};
static uint8_t cfg[BC_N] = {
    [BC_POSICION] = BC_POS_ARRIBA, [BC_ALTURA] = BARRA_ALT_PADRAO, [BC_AUTOOCULTAR] = 0, [BC_RELOJ] = 1, [BC_FECHA] = 0,
    [BC_SEGUNDOS] = 0, [BC_BAND_VOL] = 1, [BC_BAND_RED] = 1, [BC_BAND_TEMP] = 1, [BC_BAND_BAT] = 1, [BC_AGRUPAR] = 0,
    [BC_ROTULOS] = 0, [BC_ICONOS] = 0, [BC_INICIO_TXT] = 0, [BC_TEMA] = 0, [BC_MENU] = BC_MENU_SAGUI, [BC_BUSCADOR] = 1,
    [BC_TRANSLUCIDO] = 1, [BC_RECIENTES] = 1, [BC_NUSADOS] = 5, [BC_ICONOS_MENU] = 1, [BC_ANIM_INICIO] = 1, [BC_TODOS_VISTA] = 1,
};
static const uint8_t cfg_max[BC_N] = {
    [BC_POSICION] = 1, [BC_ALTURA] = 48, [BC_AUTOOCULTAR] = 1, [BC_RELOJ] = 1, [BC_FECHA] = 2, [BC_SEGUNDOS] = 1,
    [BC_BAND_VOL] = 1, [BC_BAND_RED] = 1, [BC_BAND_TEMP] = 1, [BC_BAND_BAT] = 1, [BC_AGRUPAR] = 1, [BC_ROTULOS] = 2,
    [BC_ICONOS] = 1, [BC_INICIO_TXT] = 2, [BC_TEMA] = 4, [BC_MENU] = 3, [BC_BUSCADOR] = 1, [BC_TRANSLUCIDO] = 1,
    [BC_RECIENTES] = 1, [BC_NUSADOS] = 8, [BC_ICONOS_MENU] = 1, [BC_ANIM_INICIO] = 1, [BC_TODOS_VISTA] = 1,
};

static struct {
    int alt;          /* altura efectiva de la barra (con iconos de 32 sube sola) */
    int ic;           /* tamaño de los iconos de los botones: 16 o 32 */
    int inicio_l;     /* ancho del botón Inicio */
    bool visivel;     /* con «ocultar sola»: está en la pantalla ahora */
    uint32_t fora_desde;
} g = { BARRA_ALT_PADRAO, 16, 84, true, 0 };

static int largura_barra(void);

static void g_recalcular(void)
{
    g.ic = cfg[BC_ICONOS] ? 32 : 16;
    g.alt = cfg[BC_ALTURA];
    if (g.alt < g.ic + 8) g.alt = g.ic + 8;
    if (g.alt < 20) g.alt = 20;
}

/* Rectángulo de la barra en la pantalla principal. */
static int pa_altura(void) { int l, a; telas_principal_rect(&l, &a); return a; }
int barra_alt(void) { return g.alt; }
int barra_y0(void) { return cfg[BC_POSICION] == BC_POS_ABAJO ? pa_altura() - g.alt : 0; }
int barra_topo(void) { return (cfg[BC_POSICION] == BC_POS_ARRIBA && !cfg[BC_AUTOOCULTAR]) ? g.alt : 0; }
int barra_fundo(void) { return (cfg[BC_POSICION] == BC_POS_ABAJO && !cfg[BC_AUTOOCULTAR]) ? g.alt : 0; }
bool barra_esta_visivel(void) { return !cfg[BC_AUTOOCULTAR] || g.visivel; }
/* ¿La franja de líneas [y0, y1) toca la barra (si se ve)? */
bool barra_intersecta(int y0, int y1)
{
    if (!barra_esta_visivel()) return false;
    int b0 = barra_y0();
    return y1 > b0 && y0 < b0 + g.alt;
}
/* ¿El punto está sobre la barra (si se ve)? */
bool barra_contem(int x, int y)
{
    return barra_esta_visivel() && x >= 0 && x < largura_barra() && y >= barra_y0() && y < barra_y0() + g.alt;
}
void barra_sujar(void) { gui_redesenhar(0, barra_y0(), largura_barra(), g.alt); }
void barra_tema_mudou(void) { barra_sujar(); }   /* D428: cambió el esquema de apariencia */
int barra_cfg(int i) { return i >= 0 && i < BC_N ? cfg[i] : 0; }

/* D428: el panel de la bandeja sale del esquema cuando la barra usa sus colores (tema_atualizar los pone). */
static uint32_t pn_fundo = 0x1C2630, pn_borde = 0x3E4E5C, pn_trilho = 0x0E141A, pn_botao = 0x2C3A46;

/* Los temas de color de la barra (0 oscuro, 1 claro, 2 del acento, 3 negro, 4 azul noche). */
/* D428: los iconos de la bandeja se oscurecen con una barra clara. */
static uint32_t ico_cinza = 0x6A7682, ico_apag = 0x4A5662, ico_ok = 0x6FD98F, ico_erro = 0xE0524A;

static void tema_atualizar_base(void)
{
    uint32_t a = aparencia_acento();
    const esquema_t *q = esquema();
    if (q->barra_propia) {   /* D428: la barra con los colores del esquema (el estilo elegido en Configuración no cuenta) */
        uint32_t b = q->barra, t = q->barra_texto;
        bool clara = esq_lum(b) > 140;
        tm.barra = b;
        tm.tarefa = clara ? esq_mix(b, 0, 8) : esq_mix(b, 0xFFFFFF, 14);
        tm.borda = esq_mix(b, t, 35);
        tm.foco = clara ? 0xFFFFFF : esq_mix(b, 0xFFFFFF, 28);
        tm.minimizada = clara ? esq_mix(b, 0, 3) : esq_mix(b, 0xFFFFFF, 5);
        tm.min_borda = esq_mix(b, t, 22); tm.min_texto = esq_mix(t, b, 45);
        tm.texto = t; tm.texto_foco = clara ? 0x000000 : 0xFFFFFF; tm.ico = t;
        pn_fundo = clara ? esq_mix(b, 0, 6) : esq_mix(b, 0xFFFFFF, 8); pn_borde = esq_mix(b, t, 35);
        pn_trilho = clara ? esq_mix(b, 0, 25) : esq_mix(b, 0, 40); pn_botao = tm.tarefa;
        return;
    }
    pn_fundo = 0x1C2630; pn_borde = 0x3E4E5C; pn_trilho = 0x0E141A; pn_botao = 0x2C3A46;
    switch (cfg[BC_TEMA]) {
    case 1:
        tm.barra = 0xD8DEE4; tm.tarefa = 0xEEF1F4; tm.borda = 0xA4B0BC; tm.foco = 0xFFFFFF; tm.minimizada = 0xC6CED6;
        tm.min_borda = 0xAEB8C2; tm.min_texto = 0x66727E; tm.texto = 0x1E2328; tm.texto_foco = 0x000000; tm.ico = 0x2A3640;
        break;
    case 2:
        tm.barra = aparencia_escurecer(a, 60); tm.tarefa = aparencia_escurecer(a, 35); tm.borda = aparencia_clarear(a, 10);
        tm.foco = aparencia_clarear(a, 10); tm.minimizada = aparencia_escurecer(a, 50); tm.min_borda = aparencia_escurecer(a, 25);
        tm.min_texto = aparencia_clarear(a, 55); tm.texto = 0xF2F2F2; tm.texto_foco = 0xFFFFFF; tm.ico = 0xF2F2F2;
        break;
    case 3:
        tm.barra = 0x000000; tm.tarefa = 0x1C1C1C; tm.borda = 0x3A3A3A; tm.foco = 0x3C3C3C; tm.minimizada = 0x0C0C0C;
        tm.min_borda = 0x242424; tm.min_texto = 0x808080; tm.texto = 0xD8D8D8; tm.texto_foco = 0xFFFFFF; tm.ico = 0xD8D8D8;
        break;
    case 4:
        tm.barra = 0x0E1A38; tm.tarefa = 0x1C2E5A; tm.borda = 0x34508C; tm.foco = 0x2E4C8C; tm.minimizada = 0x121E40;
        tm.min_borda = 0x22346A; tm.min_texto = 0x7C8CB4; tm.texto = 0xD6DEF2; tm.texto_foco = 0xFFFFFF; tm.ico = 0xD6DEF2;
        break;
    default:
        tm.barra = 0x18202A; tm.tarefa = 0x2C3A46; tm.borda = 0x3E4E5C; tm.foco = 0x4A5E70; tm.minimizada = 0x1E2730;
        tm.min_borda = 0x34404C; tm.min_texto = 0x8A96A2; tm.texto = 0xD8DEE4; tm.texto_foco = 0xFFFFFF; tm.ico = 0xD8DEE4;
    }
}

static void tema_atualizar(void)
{
    tema_atualizar_base();
    if (esq_lum(tm.barra) > 140) { ico_cinza = 0x4A5662; ico_apag = 0x8A96A2; ico_ok = 0x1E8A44; ico_erro = 0xC0302A; }
    else { ico_cinza = 0x6A7682; ico_apag = 0x4A5662; ico_ok = 0x6FD98F; ico_erro = 0xE0524A; }
}

/* ------------------------------------------------------------ disposición */

static janela_barra_t jb[MAX_TAREFAS];
static int njb;

typedef struct { int j, x, l, n; } botao_t;   /* j = índice en jb[] (con agrupar, el de la ventana que da la cara al grupo); n = ventanas del grupo */

static struct {
    int L;
    int relogio_x;               /* donde empieza el texto del reloj */
    botao_t bt[MAX_TAREFAS];
    int nbt;
    int mais_x;                  /* -1 = sin botón "»" */
    int ocultas[MAX_TAREFAS], nocultas;
    int fim_tarefas;             /* primer x libre después de las tareas */
    int band_x, band_l;          /* la bandeja (D114), a la izquierda del reloj */
    int nic, ic_id[8], ic_x[8];  /* iconos visibles, de izquierda a derecha (D485: hasta seis; D542: siete) */
} lay;

/* La bandeja del sistema (D114): volumen, red, temperatura y (D192) batería. */
enum { IC_TEMP, IC_REDE, IC_VOL, IC_BAT, IC_VPN, IC_DAV, IC_ABU, IC_LIN };   /* IC_ABU: D542, la aplicación de mensajes mientras corre */   /* IC_VPN: D363, solo con el túnel encendido; IC_DAV: D485, con unidades de red */
#define IC_L      16      /* los iconos se dibujan en 16x16 */
#define IC_ESP    4
#define IC_Y      ((g.alt - 1 - IC_L) / 2)
static bool bandeja_temp_visivel(void);
static bool bandeja_bat_visivel(void);
static bool bandeja_vpn_visivel(void);
static bool bandeja_dav_visivel(void);
static bool bandeja_abu_visivel(void);
static bool bandeja_lin_visivel(void);

static bool inicio_aberto;
static int minuto_mostrado = -1;
static uint32_t ajustes_vistos;
static uint32_t assinatura_vista;
static int seg_mostrado = -1;

static const char *const semana_curta[] = { N_("dom"), N_("lun"), N_("mar"), N_("mié"), N_("jue"), N_("vie"), N_("sáb") };

/* La hora en 24 h o en 12 h ("3:05 p. m."), según /etc/zona (D080). */
static void texto_hora(char *s, int max, const fuso_data_t *d)
{
    bool seg = cfg[BC_SEGUNDOS] != 0;
    if (hora_24h()) {
        if (seg) snformatar(s, (uint32_t)max, "%02u:%02u:%02u", d->hora, d->minuto, d->segundo);
        else snformatar(s, (uint32_t)max, "%02u:%02u", d->hora, d->minuto);
    } else if (seg) {
        snformatar(s, (uint32_t)max, "%2u:%02u:%02u %s", d->hora % 12 ? d->hora % 12 : 12, d->minuto, d->segundo,
                   d->hora < 12 ? _("a. m.") : _("p. m."));
    } else {
        snformatar(s, (uint32_t)max, "%2u:%02u %s", d->hora % 12 ? d->hora % 12 : 12, d->minuto,
                   d->hora < 12 ? _("a. m.") : _("p. m."));
    }
}

/* El texto del reloj: completo de 800 píxeles para arriba; en una pantalla de 640,
 * sólo el día de la semana y la hora (la fecha entera aparece al hacer clic). */
static void texto_relogio(char *s, int max, const fuso_data_t *d, bool completo)
{
    const char *dia = _(semana_curta[d->dia_semana % 7]);
    char h[16];
    texto_hora(h, sizeof h, d);
    if (completo)
        snformatar(s, (uint32_t)max, "%s %02u/%02u/%u  %s", dia, idioma_fecha_mdy() ? d->mes : d->dia,
                   idioma_fecha_mdy() ? d->dia : d->mes, d->ano, h);   /* D313: mm/dd/aaaa en inglés */
    else
        snformatar(s, (uint32_t)max, "%s %s", dia, h);
}

static int largura_barra(void) { int l, a; telas_principal_rect(&l, &a); return l; }   /* D290: la barra vive en la pantalla principal */

/* D361: la fecha en el reloj: 0 automática (con 800 píxeles o más), 1 siempre, 2 solo día y hora. */
static bool relogio_completo(void)
{
    return cfg[BC_FECHA] == 1 || (cfg[BC_FECHA] == 0 && largura_barra() >= 800);
}

static int largura_relogio(void)
{
    /* El formato tiene ancho fijo: el reloj no empuja los botones cada minuto. */
    /* El ancho se calcula con el texto más ancho de la hora y del día (en cualquier idioma). */
    const char *h = hora_24h() ? (cfg[BC_SEGUNDOS] ? "00:00:00" : "00:00") : (cfg[BC_SEGUNDOS] ? "00:00:00 p. m." : "00:00 p. m.");
    char dd[24];
    snformatar(dd, sizeof dd, "%s ", _("dom"));
    return texto_largura(relogio_completo() ? "dom 00/00/0000  " : dd) + texto_largura(h);
}

/* El ancho del botón Inicio según lo que lleva (logo, texto o los dos). */
static void inicio_medir(void)
{
    int tw = texto_largura(_("Inicio"));
    int ico = cfg[BC_INICIO_TXT] == 2 ? 0 : g.ic;
    if (cfg[BC_INICIO_TXT] == 1) g.inicio_l = 6 + ico + 6;
    else if (cfg[BC_INICIO_TXT] == 2) g.inicio_l = 8 + tw + 8;
    else {
        g.inicio_l = 6 + ico + 6 + tw + 8;
        if (g.inicio_l < 84) g.inicio_l = 84;   /* el ancho de siempre */
    }
}

static void calcular(void)
{
    g_recalcular();
    inicio_medir();
    njb = janelas_da_barra(jb, MAX_TAREFAS);
    lay.L = largura_barra();
    int lrel = cfg[BC_RELOJ] ? largura_relogio() : 0;
    lay.relogio_x = cfg[BC_RELOJ] ? lay.L - lrel - 10 : lay.L - 4;
    lay.nic = 0;
    if (cfg[BC_BAND_TEMP] && bandeja_temp_visivel()) lay.ic_id[lay.nic++] = IC_TEMP;   /* temperatura, batería, red y, pegado al reloj, el volumen */
    if (cfg[BC_BAND_BAT] && bandeja_bat_visivel()) lay.ic_id[lay.nic++] = IC_BAT;      /* D192: solo con una batería puesta */
    if (bandeja_vpn_visivel()) lay.ic_id[lay.nic++] = IC_VPN;   /* D363: el candado de la VPN, junto a la red; siempre que esté encendida */
    if (bandeja_dav_visivel()) lay.ic_id[lay.nic++] = IC_DAV;   /* D485: las unidades de red de la sesión, mientras haya alguna montada */
    if (bandeja_abu_visivel()) lay.ic_id[lay.nic++] = IC_ABU;   /* D542: Abubilla, con sus no leídos */
    if (bandeja_lin_visivel()) lay.ic_id[lay.nic++] = IC_LIN;   /* D575: Lince, con su semáforo (solo si está habilitado y corre) */
    if (cfg[BC_BAND_RED]) lay.ic_id[lay.nic++] = IC_REDE;
    if (cfg[BC_BAND_VOL]) lay.ic_id[lay.nic++] = IC_VOL;
    lay.band_l = lay.nic ? lay.nic * (IC_L + IC_ESP) - IC_ESP : 0;
    lay.band_x = lay.relogio_x - (cfg[BC_RELOJ] ? 12 : 6) - lay.band_l;
    for (int i = 0; i < lay.nic; i++) lay.ic_x[i] = lay.band_x + i * (IC_L + IC_ESP);
    lay.nbt = lay.nocultas = 0;
    lay.mais_x = -1;
    /* D361: con «agrupar», un botón por programa (rep = la ventana que da la cara; cnt = cuántas son). */
    int rep[MAX_TAREFAS], cnt[MAX_TAREFAS], ng = 0;
    for (int i = 0; i < njb; i++) {
        int k = -1;
        if (cfg[BC_AGRUPAR])
            for (int q = 0; q < ng && k < 0; q++) if (txt_compara(jb[rep[q]].processo, jb[i].processo) == 0) k = q;
        if (k < 0) { rep[ng] = i; cnt[ng] = 1; ng++; continue; }
        cnt[k]++;
        if (jb[i].foco || (!jb[rep[k]].foco && jb[rep[k]].minimizada && !jb[i].minimizada)) rep[k] = i;
    }
    int x0 = TAREFAS_X0, x1 = lay.band_x - 8, area = x1 - x0;
    lay.fim_tarefas = x0;
    if (ng == 0 || area < TAREFA_MIN) {
        for (int i = 0; i < ng; i++) lay.ocultas[lay.nocultas++] = rep[i];
        if (ng && area >= MAIS_L) lay.mais_x = x0;
        return;
    }
    int n = ng, l = (area - (n - 1) * ESPACO) / n;
    if (l < TAREFA_MIN) {
        /* No caben todas: las k primeras y el "»". La que tiene el foco queda
         * siempre visible, en el lugar de la última. */
        n = (area - MAIS_L) / (TAREFA_MIN + ESPACO);
        if (n < 1) n = 1;
        l = (area - MAIS_L - n * ESPACO) / n;
    }
    if (l > TAREFA_MAX) l = TAREFA_MAX;
    int foco = -1;
    for (int i = 0; i < ng; i++) if (jb[rep[i]].foco) foco = i;
    bool troca = foco >= n;
    for (int i = 0, x = x0; i < n; i++, x += l + ESPACO) {
        int q = (troca && i == n - 1) ? foco : i;
        lay.bt[lay.nbt++] = (botao_t){ rep[q], x, l, cnt[q] };
        lay.fim_tarefas = x + l;
    }
    for (int i = n; i < ng; i++) lay.ocultas[lay.nocultas++] = rep[(troca && i == foco) ? n - 1 : i];
    if (lay.nocultas) {
        lay.mais_x = lay.fim_tarefas + ESPACO;
        lay.fim_tarefas = lay.mais_x + MAIS_L;
    }
}

/* Una suma de todo lo que aparece en los botones: cambia cuando abre, cierra,
 * minimiza, cambia el foco o el título de alguna ventana, o cuando la pantalla
 * cambia de ancho. */
static uint32_t assinatura(void)
{
    uint32_t h = 2166136261u;
#define MISTURA(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
    MISTURA(largura_barra());
    for (int i = 0; i < BC_N; i++) MISTURA(cfg[i]);
    MISTURA(g.visivel);
    MISTURA(aparencia_acento());
    MISTURA(esquema()->versao);   /* D428 */
    MISTURA(inicio_aberto);
    MISTURA(lay.nic);
    MISTURA(njb);
    for (int i = 0; i < njb; i++) {
        MISTURA(jb[i].id);
        MISTURA(jb[i].minimizada | jb[i].foco << 1);
        for (const char *c = jb[i].titulo; *c; c++) MISTURA((uint8_t)*c);
    }
#undef MISTURA
    return h;
}

static void registrar(void)
{
    char s[400];
    int k = snformatar(s, sizeof s, "[GUI] barra %d: inicio %d+%d, %d tarefas:", lay.L, INICIO_X, INICIO_L, njb);
    for (int i = 0; i < lay.nbt && k < (int)sizeof s - 40; i++) {
        janela_barra_t *b = &jb[lay.bt[i].j];
        k += snformatar(s + k, sizeof s - (uint32_t)k, " %d@%d+%d%s", b->id, lay.bt[i].x, lay.bt[i].l,
                        b->foco ? "f" : b->minimizada ? "m" : "");
    }
    if (lay.mais_x >= 0 && k < (int)sizeof s - 40)
        k += snformatar(s + k, sizeof s - (uint32_t)k, ", mais %d (%d ocultas)", lay.mais_x, lay.nocultas);
    if (k < (int)sizeof s - 20) snformatar(s + k, sizeof s - (uint32_t)k, ", relogio %d", lay.relogio_x);
    klog("%s\n", s);
    /* Los iconos de la bandeja, de izquierda a derecha (D114). */
    k = snformatar(s, sizeof s, "[GUI] bandeja %d+%d:", lay.band_x, lay.band_l);
    for (int i = 0; i < lay.nic; i++)
        k += snformatar(s + k, sizeof s - (uint32_t)k, " %s@%d", lay.ic_id[i] == IC_VOL ? "vol" : lay.ic_id[i] == IC_REDE ? "red"
                        : lay.ic_id[i] == IC_BAT ? "bat" : lay.ic_id[i] == IC_VPN ? "vpn" : lay.ic_id[i] == IC_DAV ? "dav" : lay.ic_id[i] == IC_ABU ? "abu" : lay.ic_id[i] == IC_LIN ? "lin" : "temp", lay.ic_x[i]);
    klog("%s\n", s);
}

/* ------------------------------------------------------------ íconos */

/* El ícono de un programa por el nombre del proceso (el archivo en /bin). */
static const desenho_t *icone_do_processo(const char *nome)
{
    static const struct { const char *nome; const desenho_t *d; } t[] = {
        { "arquivos", &arte_icone_arquivos }, { "terminal", &arte_icone_terminal }, { "editor", &arte_icone_editor },
        { "calculadora", &arte_icone_calculadora }, { "banana", &arte_icone_banana },
        { "sagui3d", &arte_icone_sagui3d }, { "sobre-o-sistema", &arte_icone_sobre },
        { "tareas", &arte_icone_tarefas }, { "visor", &arte_icone_visor }, { "paint", &arte_icone_paint }, { "chip8", &arte_icone_chip8 }, { "configuracion", &arte_icone_configuracion }, { "discos", &arte_icone_discos },
        { "pantalla", &arte_mini_pantalla }, { "cipo", &arte_mini_cipo }, { "markdown", &arte_mini_markdown },
        { "infopc", &arte_mini_infopc }, { "ejecutar", &arte_inicio }, { "mico", &arte_mini_mico },
        /* D139: os programas que estavam sem icone. */
        { "recortes", &arte_mini_recortes }, { "icones", &arte_mini_icones },
        { "musica", &arte_mini_musica }, { "midi", &arte_mini_musica }, { "sintonia", &arte_mini_musica }, { "zona", &arte_mini_relogio },
        { "visorpdf", &arte_mini_visorpdf }, { "reproductor", &arte_mini_video }, { "camara", &arte_mini_video }, { "grabadora", &arte_mini_musica }, { "convertir-audio", &arte_mini_musica },
        { "ia", &arte_mini_ia }, { "vps", &arte_mini_vps }, { "exploradorbd", &arte_mini_exploradorbd }, { "exploradorsqlite", &arte_mini_exploradorsqlite }, { "exploradorlmk", &arte_mini_exploradorlmk }, { "macaco", &arte_mini_macaco }, { "pluma", &arte_mini_pluma }, { "tucan", &arte_mini_tucan }, { "arara", &arte_mini_arara }, { "quati", &arte_mini_quati }, { "gebramini", &arte_mini_gebramini }, { "planomini", &arte_mini_planomini }, { "spider", &arte_mini_spider },
        { "jclic", &arte_mini_jclic }, { "jclicbajar", &arte_mini_jclicbajar },   /* D185 */
        { "jabuti", &arte_mini_jabuti }, { "ayuda-gui", &arte_mini_ayuda },   /* D377 */
        { "aoen", &arte_mini_aoen }, { "aoen-config", &arte_mini_aoen },   /* D382 */
        { "vnc", &arte_mini_pantalla },   /* D254 */
#ifndef SAGUI_SEM_GPL
        { "dosbox", &arte_mini_dosbox }, { "recreativa", &arte_mini_recreativa },   /* D294 */
        { "doom", &arte_mini_doom }, { "freedoom", &arte_mini_doom }, { "chocolate-doom", &arte_mini_doom },   /* D383 */
        { "tzar", &arte_mini_tzar },   /* D417 */
#endif
    };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++)
        if (txt_compara(nome, t[i].nome) == 0) return t[i].d;
    return NULL;
}

const desenho_t *barra_icone_processo(const char *nome) { return icone_do_processo(nome); }   /* Alt+Tab (D119) */

/* ------------------------------------------------------------ dibujo */

/* Un icono de los botones al tamaño elegido: 16 (los de 32 reducidos a la mitad) o 32 (los de 16, ampliados). */
static void icone_desenhar(superficie_t *s, int x, int y, const desenho_t *d)
{
    if (g.ic == 16) sup_desenho_metade(s, x, y, d);
    else sup_desenho(s, x, y, d, d->largura >= 32 ? 1 : 2);
}

static void desenhar_inicio(superficie_t *s)
{
    uint32_t fundo = inicio_aberto ? COR_INICIO_ABERTO : COR_INICIO;
    sup_retangulo(s, INICIO_X, BOTAO_Y, INICIO_L, BOTAO_A, fundo);
    sup_moldura(s, INICIO_X, BOTAO_Y, INICIO_L, BOTAO_A, inicio_aberto ? aparencia_escurecer(aparencia_acento(), 55) : aparencia_clarear(aparencia_acento(), 20));
    int tx = INICIO_X + 6;
    if (cfg[BC_INICIO_TXT] != 2) {
        icone_desenhar(s, INICIO_X + 6, BOTAO_Y + (BOTAO_A - g.ic) / 2, &arte_inicio);
        tx = INICIO_X + 6 + g.ic + 6;
    } else {
        tx = INICIO_X + 8;
    }
    if (cfg[BC_INICIO_TXT] != 1) {
        sup_texto(s, tx, TEXTO_Y, _("Inicio"), 0xFFFFFF);
        sup_texto(s, tx + 1, TEXTO_Y, _("Inicio"), 0xFFFFFF);   /* negrita: la misma letra a un píxel al lado */
    }
}

static void desenhar_tarefa(superficie_t *s, botao_t *b)
{
    janela_barra_t *j = &jb[b->j];
    uint32_t fundo = j->foco ? COR_FOCO : j->minimizada ? COR_MINIMIZADA : COR_TAREFA;
    uint32_t borda = j->minimizada ? COR_MIN_BORDA : COR_TAREFA_BORDA;
    uint32_t cor = j->minimizada ? COR_MIN_TEXTO : j->foco ? tm.texto_foco : tm.texto;
    sup_retangulo(s, b->x, BOTAO_Y, b->l, BOTAO_A, fundo);
    sup_moldura(s, b->x, BOTAO_Y, b->l, BOTAO_A, borda);
    if (j->foco) sup_retangulo(s, b->x + 1, BOTAO_Y + BOTAO_A - 3, b->l - 2, 2, COR_FOCO_MARCA);
    const desenho_t *ic = icone_do_processo(j->processo);
    int iy = BOTAO_Y + (BOTAO_A - g.ic) / 2;
    if (cfg[BC_ROTULOS] == 1) {   /* solo el icono, centrado (sin icono propio: la inicial del título) */
        if (ic) icone_desenhar(s, b->x + (b->l - g.ic) / 2, iy, ic);
        else { char c[2] = { j->titulo[0] ? j->titulo[0] : '?', 0 }; sup_texto(s, b->x + (b->l - 8) / 2, TEXTO_Y, c, cor); }
        if (b->n > 1) {   /* un grupo: dos rayitas a la derecha */
            sup_retangulo(s, b->x + b->l - 5, BOTAO_Y + 4, 1, BOTAO_A - 8, cor);
            sup_retangulo(s, b->x + b->l - 3, BOTAO_Y + 4, 1, BOTAO_A - 8, cor);
        }
        return;
    }
    int tx = b->x + 6;
    if (ic && cfg[BC_ROTULOS] != 2) { icone_desenhar(s, b->x + 4, iy, ic); tx = b->x + 4 + g.ic + 4; }
    /* El título cortado en lo que cabe; si se cortó, termina en "..". */
    int cabe = (b->x + b->l - 4 - tx) / 8;
    char t[64];
    if (b->n > 1) snformatar(t, sizeof t, "(%d) %s", b->n, j->titulo);
    else txt_copia_n(t, j->titulo, sizeof t);
    t[47] = 0;
    if (cabe < 1) return;
    if ((int)txt_tamanho(t) > cabe) {
        t[cabe] = 0;
        if (cabe >= 4) t[cabe - 1] = t[cabe - 2] = '.';
    }
    sup_texto(s, tx, TEXTO_Y, t, cor);
}

static void desenhar_mais(superficie_t *s)
{
    sup_retangulo(s, lay.mais_x, BOTAO_Y, MAIS_L, BOTAO_A, COR_TAREFA);
    sup_moldura(s, lay.mais_x, BOTAO_Y, MAIS_L, BOTAO_A, COR_TAREFA_BORDA);
    sup_texto(s, lay.mais_x + (MAIS_L - 8) / 2, TEXTO_Y, "»", tm.texto_foco);
}

/* ------------------------------------------------------------ bandeja (D114) */

/* Tres iconos a la izquierda del reloj: temperatura de la CPU (sólo si se puede
 * leer), red y volumen. Una vez por segundo (como el reloj) se leen el audio,
 * la red y los sensores; sólo si algo cambió se ensucia el rectángulo de la
 * bandeja. El clic abre un panel emergente propio (no es un menú contextual:
 * lleva un control deslizante y un botón) y, con el ratón encima, aparece una
 * ayuda ("sin sonido", la IP...). Sin syscalls nuevas: el kernel lee
 * directo audio.c, rede.c y sensores.c. */

enum { P_NADA, P_VOL, P_RED, P_TEMP, P_BAT };
#define COR_ICO       (tm.ico)
/* D428: los iconos de la bandeja se oscurecen con una barra clara (tema_atualizar los pone). */
#define COR_ICO_CINZA ico_cinza
#define COR_ICO_APAG  ico_apag
#define COR_ICO_OK    ico_ok
#define COR_ICO_ERRO  ico_erro
#define COR_TEMP_QUENTE 0xFFB02E     /* >= 70 °C */
#define COR_TEMP_ALTA   0xFF4A3A     /* >= 79 °C */
#define TEMP_QUENTE_MC  70000
#define TEMP_ALTA_MC    79000
/* D428: el panel de la bandeja sale del esquema cuando la barra usa sus colores (tema_atualizar los pone). */
#define COR_PAINEL      pn_fundo
#define COR_PAINEL_BORDA pn_borde
#define COR_TRILHO      pn_trilho
#define COR_BOTAO_BAND  pn_botao
#define COR_BAT_BAIXA   0xFF4A3A     /* D192: menos del 15 % y sin cargar */
#define COR_BAT_RAIO    0xFFD23F     /* el rayo de "cargando" */
#define BAT_COR_AVISO   15           /* % : el relleno pasa a rojo */
#define BAT_AVISO       10           /* % : una notificación (una vez por bajada) */
#define BAT_REARMAR     12

static struct {
    bool lido;                   /* ya hubo una lectura */
    int  som, vol, mudo;         /* AUDIO_SEM_PLACA/FUNCIONANDO/..., 0-100, 0/1 */
    int  rede;                   /* 0 sin tarjeta, 1 sin conexión, 2 conectado */
    bool temp_ok;
    int  temp_mc;
    unsigned thr;                /* SENS_THR_* */
    bool bat_ok;                 /* D192: hay batería puesta (bateria.c, uACPI) */
    bool bat_avisou;             /* ya se avisó de batería baja en esta bajada */
    int  vpn;                    /* D363: 0 sin túnel, 1 encendido sin saludo, 2 con saludo */
    char vpn_nome[16];
    int  dav, dav_sem;           /* D485: unidades de red de la sesión y cuántas sin conexión */
    char dav_nome[PONTE_NOME_MAX];
    int  abu;                    /* D542: no leídos de Abubilla (-1 = no corre) */
    int  lin, lin_est;           /* D575: issues y PR abiertos de Lince (-1 = no corre) y su semáforo (0 gris, 1 verde, 2 ámbar, 3 rojo) */
    info_bateria_t bat;
    uint32_t tique, hash, hash_log;
    bool lido_log;
} tb;
static info_rede_t rd;
static bool rd_tem;
static info_wifi_t wf;           /* D215: el pincho Wi-Fi */
/* D604: varias interfaces (cable, cada Wi-Fi, la VPN): con más de una, el panel de red las lista todas. */
#define RL_MAX 8
static rede_linha_t rl[RL_MAX];
static int nrl;
static struct { uint32_t estado; char ssid[33]; uint8_t qual; bool buscando; } rlw[RL_MAX];
static bool rede_varias(void) { return nrl > 1; }

static struct { int tipo, x, y, l, a; bool arrasta; } pop;
static struct { int ic, x, y, l; char t[72]; } dica = { .ic = -1 };

static bool bandeja_temp_visivel(void) { return tb.temp_ok; }
static bool bandeja_bat_visivel(void) { return tb.bat_ok; }
static bool bandeja_vpn_visivel(void) { return tb.vpn != 0; }
static bool bandeja_dav_visivel(void) { return tb.dav != 0; }

/* D542: el indicador de la aplicación de mensajes. Un solo hueco: el proceso que lo pone y sus no leídos. Si el proceso
 * ya no existe, el icono desaparece solo (el programa lo quita al salir, pero un fallo no lo deja colgado). */
static struct { int pid; uint32_t uid, n; } abu_ind;
/* D575: Lince usa la misma llamada con op = 1: n = issues y PR abiertos, c = semáforo (0 gris, 1 verde, 2 ámbar, 3 rojo). */
static struct { int pid; uint32_t uid, n, est; } lin_ind;
int32_t sis_bandeja_app(uint32_t op, uint32_t n, uint32_t c, uint32_t d, uint32_t e)
{
    (void)d; (void)e;
    processo_t *p = processo_recursos();
    if (op == 1) {   /* Lince: n es el contador y c el estado; BANDEJA_APP_QUITAR lo quita */
        if (n == BANDEJA_APP_QUITAR) { if (lin_ind.pid == p->pid) lin_ind.pid = 0; }
        else { lin_ind.pid = p->pid; lin_ind.uid = p->uid; lin_ind.n = n > 999 ? 999 : n; lin_ind.est = c > 3 ? 0 : c; }
        barra_sujar();
        return 0;
    }
    /* Abubilla (op = 0): n = no leídos */
    if (n == BANDEJA_APP_QUITAR) { if (abu_ind.pid == p->pid) abu_ind.pid = 0; }
    else { abu_ind.pid = p->pid; abu_ind.uid = p->uid; abu_ind.n = n > 999 ? 999 : n; }
    barra_sujar();
    return 0;
}
static int abu_ler(void)
{
    if (!abu_ind.pid) return -1;
    processo_t *p = processo_por_pid(abu_ind.pid);
    if (!p || p->estado == P_ZUMBI || p->estado == P_LIVRE || abu_ind.uid != permisos_uid_inicial()) return -1;
    return (int)abu_ind.n;
}
static int lin_ler(int *est)
{
    if (!lin_ind.pid) return -1;
    processo_t *p = processo_por_pid(lin_ind.pid);
    if (!p || p->estado == P_ZUMBI || p->estado == P_LIVRE || lin_ind.uid != permisos_uid_inicial()) return -1;
    *est = (int)lin_ind.est;
    return (int)lin_ind.n;
}
static bool bandeja_abu_visivel(void) { return tb.lido && tb.abu >= 0; }
static bool bandeja_lin_visivel(void) { return tb.lido && tb.lin >= 0; }

/* Punto de enganche de la mejora 061 (frecuencia de la CPU): si la CPU está
 * reduciendo la frecuencia por temperatura, el icono lo marca. Hoy sale del
 * indicador de throttling de INFO_SENSORES; la 061 puede cambiar sólo esto. */
static bool bandeja_limitada_termica(void) { return (tb.thr & SENS_THR_TERMICO) != 0; }

static void ip_texto(char *s, int max, uint32_t ip)
{
    snformatar(s, (uint32_t)max, "%u.%u.%u.%u", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
}

static uint32_t bandeja_ler(void)
{
    tb.som = audio_mestre(&tb.vol, &tb.mudo);
    rd_tem = rede_bandeja(&rd);
    tb.rede = (!rd_tem || !rd.ativa) ? 0 : (rd.cabo && rd.ip && !rd.desativada) ? 2 : 1;
    wifi_info(&wf);
    if (!tb.rede && wf.estado != WIFI_SEM_PINCHO) tb.rede = 1;   /* solo el Wi-Fi, sin conectar */
    nrl = rede_bandeja_lista(rl, RL_MAX);   /* D604 */
    for (int w = 0; w < WIFI_MAX_ADAPTADORES && nrl < RL_MAX; w++) {   /* los adaptadores sin interfaz (fallaron, iniciando) */
        uint32_t e; char ss[2]; uint8_t q; bool b;
        bool ja = false;
        for (int i = 0; i < nrl; i++) if (rl[i].wifi && rl[i].wslot == w) ja = true;
        if (ja || !wifi_resumo(w, &e, ss, sizeof ss, &q, &b) || e == WIFI_SEM_PINCHO) continue;
        memset(&rl[nrl], 0, sizeof rl[nrl]);
        snformatar(rl[nrl].nome, sizeof rl[nrl].nome, "wlan%d", w);
        rl[nrl].wifi = 1;
        rl[nrl++].wslot = (int8_t)w;
    }
    for (int i = 0; i < nrl; i++) {
        memset(&rlw[i], 0, sizeof rlw[i]);
        if (rl[i].wifi) wifi_resumo(rl[i].wslot, &rlw[i].estado, rlw[i].ssid, sizeof rlw[i].ssid, &rlw[i].qual, &rlw[i].buscando);
    }
    unsigned thr = 0;
    int mc = 0;
    tb.temp_ok = sensores_temp_bandeja(&mc, &thr);
    tb.temp_mc = tb.temp_ok ? mc : 0;
    tb.thr = thr;
    tb.bat_ok = bateria_estado(&tb.bat);
    bool vpn_con = false;
    tb.vpn = tunel_bandeja(&vpn_con, tb.vpn_nome, sizeof tb.vpn_nome) ? (vpn_con ? 2 : 1) : 0;
    tb.dav = ponte_bandeja(permisos_uid_inicial(), &tb.dav_sem, tb.dav_nome, sizeof tb.dav_nome);
    tb.abu = abu_ler();
    tb.lin = lin_ler(&tb.lin_est);
    tb.lido = true;
    uint32_t h = 2166136261u;
#define MIST(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
    MIST(tb.som); MIST(tb.vol); MIST(tb.mudo); MIST(tb.rede); MIST(tb.temp_ok); MIST(tb.temp_mc / 1000); MIST(tb.thr);
    MIST(rd.ip); MIST(rd.roteador); MIST(rd.dns); MIST(rd.dhcp_estado); MIST(rd.cabo); MIST(rd.desativada);
    MIST(wf.estado); MIST(wf.qualidade / 25); MIST(wf.seguranca);
    MIST(tb.abu); MIST(tb.lin); MIST(tb.lin_est);
    MIST(nrl);
    for (int i = 0; i < nrl; i++) { MIST(rl[i].ligada | rl[i].enlace << 1 | rl[i].principal << 2 | rl[i].desativada << 3); MIST(rl[i].ip);
                                    MIST(rlw[i].estado); MIST(rlw[i].qual / 25); MIST(rlw[i].buscando); }
    MIST(tb.vpn); MIST(tb.dav); MIST(tb.dav_sem); MIST(tb.bat_ok); MIST(tb.bat.porcentagem); MIST(tb.bat.estado); MIST(tb.bat.adaptador); MIST(tb.bat.minutos);
#undef MIST
    return h;
}

static uint32_t cor_temp(void)
{
    return tb.temp_mc >= TEMP_ALTA_MC ? COR_TEMP_ALTA : tb.temp_mc >= TEMP_QUENTE_MC ? COR_TEMP_QUENTE : COR_ICO_OK;
}

/* ---- los iconos (16x16) */

static void ico_volume(superficie_t *s, int x, int y)
{
#define R(a, b, c, d, cor) sup_retangulo(s, x + (a), y + (b), (c), (d), (cor))
    bool sem = tb.som != AUDIO_FUNCIONANDO;
    uint32_t c = sem ? COR_ICO_APAG : COR_ICO;
    R(1, 5, 3, 6, c);
    for (int i = 0; i < 4; i++) R(4 + i, 4 - i, 1, 8 + 2 * i, c);
    if (sem) return;
    if (tb.mudo || tb.vol == 0) {   /* tachado */
        for (int i = 0; i < 6; i++) { R(9 + i, 5 + i, 2, 1, COR_ICO_ERRO); R(9 + i, 10 - i, 2, 1, COR_ICO_ERRO); }
        return;
    }
    R(9, 5, 1, 6, c);
    if (tb.vol > 33) R(11, 3, 1, 10, c);
    if (tb.vol > 66) R(13, 1, 1, 14, c);
}

/* D215: con el Wi-Fi, abanico de cuatro arcos (de abajo arriba), encendidos
 * según la calidad de la señal; sin conectar, en gris con la cruz. */
static bool bandeja_wifi(void)
{
    return wf.estado != WIFI_SEM_PINCHO && (rd.wifi || !rd_tem);   /* D604: la principal es una Wi-Fi (wlan0, wlan1...) */
}

static void ico_wifi(superficie_t *s, int x, int y)
{
    bool ok = tb.rede == 2 && wf.estado == WIFI_CONECTADO;
    int acesos = ok ? 1 + (wf.qualidade >= 25) + (wf.qualidade >= 50) + (wf.qualidade >= 75) : 0;
    /* el punto; en rojo con WEP (D220: la conexión no protege nada) */
    R(7, 13, 2, 2, ok ? (wf.seguranca == WIFI_WEP ? COR_ICO_ERRO : COR_ICO_OK) : COR_ICO_CINZA);
    for (int a = 1; a <= 3; a++) {                            /* arcos: dos tramos inclinados y el techo */
        uint32_t c = a < acesos ? COR_ICO_OK : ok ? COR_ICO_APAG : COR_ICO_CINZA;
        int r = 3 * a, cy = 13 - r;
        R(8 - r, cy + 2, 1, 2, c); R(7 + r, cy + 2, 1, 2, c);
        R(8 - r + 1, cy + 1, 1, 1, c); R(6 + r, cy + 1, 1, 1, c);
        R(8 - r + 2, cy, 2 * r - 4, 1, c);
    }
    if (!ok)
        for (int i = 0; i < 5; i++) { R(i, i, 2, 1, COR_ICO_ERRO); R(i, 4 - i, 2, 1, COR_ICO_ERRO); }
}

static void ico_rede(superficie_t *s, int x, int y)
{
    if (bandeja_wifi()) { ico_wifi(s, x, y); return; }
    uint32_t c = tb.rede == 2 ? COR_ICO_OK : tb.rede == 1 ? COR_ICO_CINZA : COR_ICO_APAG;
    for (int i = 0; i < 4; i++) R(1 + 4 * i, 13 - (3 + 3 * i), 3, 3 + 3 * i + 1, c);
    if (tb.rede == 1)   /* sin conexión: una cruz roja arriba a la izquierda */
        for (int i = 0; i < 5; i++) { R(i, i, 2, 1, COR_ICO_ERRO); R(i, 4 - i, 2, 1, COR_ICO_ERRO); }
}

static void ico_temp(superficie_t *s, int x, int y)
{
    uint32_t c = cor_temp();
    int t = tb.temp_mc / 1000;
    int h = 1 + (t < 30 ? 0 : t > 90 ? 60 : t - 30) * 7 / 60;
    R(6, 1, 4, 10, 0x8A96A2);          /* tubo */
    R(7, 2, 2, 8, COR_BARRA);
    R(4, 10, 8, 5, 0x8A96A2);          /* bulbo */
    R(5, 11, 6, 3, c);
    R(7, 10 - h, 2, h, c);             /* el mercurio */
    if (bandeja_limitada_termica()) R(11, 1, 4, 4, COR_TEMP_ALTA);   /* limitada por temperatura (061) */
}

/* D192: la batería tumbada (cuerpo de 13x8 y el borne a la derecha), con el
 * relleno según el porcentaje: verde, o rojo por debajo del 15 % si no está
 * cargando; con el rayo amarillo encima si está cargando. Nivel desconocido:
 * sin relleno. */
static void ico_bateria(superficie_t *s, int x, int y)
{
    int pct = tb.bat.porcentagem;
    bool carga = (tb.bat.estado & BATERIA_CARREGANDO) != 0;
    uint32_t enche = pct < BAT_COR_AVISO && !carga ? COR_BAT_BAIXA : COR_ICO_OK;
    R(1, 4, 13, 1, COR_ICO);  R(1, 11, 13, 1, COR_ICO);   /* el cuerpo */
    R(1, 4, 1, 8, COR_ICO);   R(13, 4, 1, 8, COR_ICO);
    R(14, 6, 2, 4, COR_ICO);                              /* el borne */
    int w = pct < 0 ? 0 : (pct * 9 + 50) / 100;
    if (pct > 0 && w == 0) w = 1;
    if (w) R(3, 6, w, 4, enche);
    if (carga) {                                          /* el rayo, de arriba a la derecha hacia abajo a la izquierda */
        R(8, 2, 2, 1, COR_BAT_RAIO); R(7, 3, 2, 1, COR_BAT_RAIO); R(6, 4, 2, 1, COR_BAT_RAIO);
        R(5, 5, 2, 1, COR_BAT_RAIO); R(5, 6, 5, 1, COR_BAT_RAIO); R(8, 7, 2, 1, COR_BAT_RAIO);
        R(7, 8, 2, 1, COR_BAT_RAIO); R(6, 9, 2, 1, COR_BAT_RAIO); R(5, 10, 2, 1, COR_BAT_RAIO);
        R(5, 11, 1, 2, COR_BAT_RAIO);
    }
}
/* D363: un candado; verde con saludo, gris mientras espera al servidor. */
static void ico_vpn(superficie_t *s, int x, int y)
{
    uint32_t c = tb.vpn == 2 ? COR_ICO_OK : COR_ICO_CINZA;
    R(4, 2, 8, 1, c); R(3, 3, 1, 4, c); R(12, 3, 1, 4, c);   /* el arco */
    R(2, 7, 12, 8, c);                                       /* el cuerpo */
    R(7, 9, 2, 4, COR_BARRA);                                /* la cerradura */
}
/* D485: una unidad (un disco con una antena): verde si todas tienen conexión, gris con una cruz roja si alguna no. */
static void ico_dav(superficie_t *s, int x, int y)
{
    uint32_t c = tb.dav_sem ? COR_ICO_CINZA : COR_ICO_OK;
    R(1, 9, 14, 6, c);                                       /* el disco */
    R(11, 11, 2, 2, COR_BARRA);                              /* su luz */
    R(7, 4, 2, 5, c);                                        /* la antena */
    R(4, 2, 8, 1, c); R(3, 3, 1, 1, c); R(12, 3, 1, 1, c);   /* las ondas */
    if (tb.dav_sem)
        for (int i = 0; i < 5; i++) { R(i, i, 2, 1, COR_ICO_ERRO); R(i, 4 - i, 2, 1, COR_ICO_ERRO); }
}
/* D542: Abubilla: un globo de conversación (azul si no hay nada nuevo) y, con mensajes sin leer, la insignia roja con su cifra (3x5). */
static void ico_abu(superficie_t *s, int x, int y)
{
    static const uint16_t dig[10] = { 0x7B6F, 0x2C92, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF };
    uint32_t c = tb.abu > 0 ? COR_ICO_OK : COR_ICO_CINZA;
    R(1, 3, 12, 8, c); R(2, 2, 10, 1, c); R(2, 11, 10, 1, c);   /* el globo */
    R(3, 12, 2, 3, c); R(4, 11, 1, 1, c);                       /* su rabito */
    R(4, 5, 6, 1, COR_BARRA); R(4, 8, 4, 1, COR_BARRA);          /* líneas de texto */
    if (tb.abu > 0) {
        int v = tb.abu > 9 ? 9 : tb.abu;
        R(9, 0, 7, 9, COR_ICO_ERRO);
        for (int fy = 0; fy < 5; fy++)
            for (int fx = 0; fx < 3; fx++)
                if (dig[v] & (1 << (14 - (fy * 3 + fx)))) R(11 + fx, 2 + fy, 1, 1, 0xFFFFFF);
        if (tb.abu > 9) R(15, 1, 1, 1, 0xFFFFFF);   /* «9+» */
    }
}
/* D575: Lince: la cara de un lince (orejas con pincel) con el color del semáforo del CI (gris, verde, ámbar, rojo) y, con issues o PR
 * abiertos, la insignia con su cifra (3x5, como la de Abubilla). */
static void ico_lin(superficie_t *s, int x, int y)
{
    static const uint16_t dig[10] = { 0x7B6F, 0x2C92, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF };
    uint32_t c = tb.lin_est == 1 ? COR_ICO_OK : tb.lin_est == 2 ? COR_TEMP_QUENTE : tb.lin_est == 3 ? COR_ICO_ERRO : COR_ICO_CINZA;
    R(1, 1, 2, 4, c); R(0, 0, 1, 2, c); R(2, 5, 1, 1, c);      /* oreja izquierda y su pincel */
    R(9, 1, 2, 4, c); R(11, 0, 1, 2, c); R(10, 5, 1, 1, c);    /* oreja derecha */
    R(2, 5, 9, 8, c); R(3, 13, 7, 1, c); R(1, 7, 1, 4, c); R(11, 7, 1, 4, c);   /* la cabeza */
    R(4, 7, 2, 2, COR_BARRA); R(8, 7, 2, 2, COR_BARRA);        /* los ojos */
    R(6, 10, 2, 1, COR_BARRA);                                 /* la nariz */
    if (tb.lin > 0) {
        int v = tb.lin > 9 ? 9 : tb.lin;
        R(9, 7, 7, 9, 0x303030);
        for (int fy = 0; fy < 5; fy++)
            for (int fx = 0; fx < 3; fx++)
                if (dig[v] & (1 << (14 - (fy * 3 + fx)))) R(11 + fx, 9 + fy, 1, 1, 0xFFFFFF);
        if (tb.lin > 9) R(15, 8, 1, 1, 0xFFFFFF);   /* «9+» */
    }
}
#undef R

static void bandeja_desenhar(superficie_t *s)
{
    for (int i = 0; i < lay.nic; i++) {
        int x = lay.ic_x[i];
        if (lay.ic_id[i] == IC_VOL) ico_volume(s, x, IC_Y);
        else if (lay.ic_id[i] == IC_REDE) ico_rede(s, x, IC_Y);
        else if (lay.ic_id[i] == IC_BAT) ico_bateria(s, x, IC_Y);
        else if (lay.ic_id[i] == IC_VPN) ico_vpn(s, x, IC_Y);
        else if (lay.ic_id[i] == IC_DAV) ico_dav(s, x, IC_Y);
        else if (lay.ic_id[i] == IC_ABU) ico_abu(s, x, IC_Y);
        else if (lay.ic_id[i] == IC_LIN) ico_lin(s, x, IC_Y);
        else ico_temp(s, x, IC_Y);
    }
}

/* ---- textos */

static void dica_texto(int id, char *t, int max)
{
    char ip[20];
    if (id == IC_VOL) {
        if (tb.som != AUDIO_FUNCIONANDO) snformatar(t, (uint32_t)max, _("Sin sonido"));
        else if (tb.mudo) snformatar(t, (uint32_t)max, _("Volumen: silencio"));
        else snformatar(t, (uint32_t)max, _("Volumen: %d %%"), tb.vol);
    } else if (id == IC_REDE) {
        ip_texto(ip, sizeof ip, rd.ip);
        if (tb.rede == 2) snformatar(t, (uint32_t)max, _("Red: %s (%s, %s)"), ip, rd.nome, rd.driver[0] ? rd.driver : "?");
        else if (tb.rede == 1) snformatar(t, (uint32_t)max, _("Sin conexión (%s)"), rd.nome);
        else snformatar(t, (uint32_t)max, _("Sin tarjeta de red"));
    } else if (id == IC_VPN) {
        snformatar(t, (uint32_t)max, tb.vpn == 2 ? _("VPN: %s (conectada)") : _("VPN: %s (esperando al servidor)"), tb.vpn_nome);
    } else if (id == IC_DAV) {
        if (tb.dav == 1) snformatar(t, (uint32_t)max, tb.dav_sem ? _("Unidad de red %s: sin conexión") : _("Unidad de red %s: conectada"), tb.dav_nome);
        else snformatar(t, (uint32_t)max, _("Unidades de red: %d (%d sin conexión)"), tb.dav, tb.dav_sem);
    } else if (id == IC_ABU) {
        if (tb.abu > 0) snformatar(t, (uint32_t)max, _("Abubilla: %d mensajes sin leer"), tb.abu);
        else snformatar(t, (uint32_t)max, _("Abubilla: sin mensajes nuevos"));
    } else if (id == IC_LIN) {
        const char *e = tb.lin_est == 1 ? _("CI bien") : tb.lin_est == 2 ? _("CI en curso") : tb.lin_est == 3 ? _("CI falla") : _("sin datos de CI");
        snformatar(t, (uint32_t)max, _("Lince: %s, %d issues y PR abiertos"), e, tb.lin);
    } else if (id == IC_BAT) {
        char tm[24];
        int pct = tb.bat.porcentagem;
        bateria_texto_tempo(tb.bat.minutos, tm, sizeof tm);
        if (pct < 0) snformatar(t, (uint32_t)max, _("Batería: nivel desconocido"));
        else if (tb.bat.estado & BATERIA_CARREGANDO)
            snformatar(t, (uint32_t)max, tm[0] ? _("Batería: %d %% (cargando, %s para llenarse)") : _("Batería: %d %% (cargando)"), pct, tm);
        else if (tb.bat.estado & BATERIA_DESCARREGANDO)
            snformatar(t, (uint32_t)max, tm[0] ? _("Batería: %d %% (quedan %s)") : _("Batería: %d %%"), pct, tm);
        else snformatar(t, (uint32_t)max, tb.bat.adaptador == 2 ? _("Batería: %d %% (enchufado)") : _("Batería: %d %%"), pct);
    } else {
        snformatar(t, (uint32_t)max, _("CPU: %d °C%s"), tb.temp_mc / 1000, bandeja_limitada_termica() ? _(" (limitada)") : "");
    }
}

static int icone_em(int x, int y)
{
    if (!barra_esta_visivel() || y < barra_y0() || y >= barra_y0() + g.alt) return -1;
    for (int i = 0; i < lay.nic; i++)
        if (x >= lay.ic_x[i] - IC_ESP / 2 && x < lay.ic_x[i] + IC_L + IC_ESP / 2) return lay.ic_id[i];
    return -1;
}

static int icone_x(int id)
{
    for (int i = 0; i < lay.nic; i++) if (lay.ic_id[i] == id) return lay.ic_x[i];
    return lay.band_x;
}

/* ---- el panel emergente */

static void sujar_painel(void) { if (pop.tipo) gui_redesenhar(pop.x, pop.y, pop.l + 5, pop.a + 5); }
static void sujar_dica(void) { if (dica.ic >= 0) gui_redesenhar(dica.x, dica.y, dica.l + 4, 22); }
static void sujar_bandeja(void) { gui_redesenhar(lay.band_x - 3, barra_y0(), lay.band_l + 6, g.alt); }

#define VOL_SX   12
#define VOL_SY   36
#define VOL_SA   6
#define BTN_Y    54            /* "Silenciar" en el panel del volumen */
#define BTN_A    18
#define RED_BTN_L 132
/* D604: el panel con varias interfaces: una fila de dos líneas por interfaz, con su botón a la derecha. */
#define RM_Y0    28
#define RM_FILA  38
#define RM_BTN_L 104

static void painel_fechar(void)
{
    if (!pop.tipo) return;
    sujar_painel();
    pop.tipo = P_NADA;
    pop.arrasta = false;
}

static void painel_abrir(int id)
{
    painel_fechar();
    if (dica.ic >= 0) { sujar_dica(); dica.ic = -1; }
    pop.tipo = id == IC_VOL ? P_VOL : id == IC_REDE ? P_RED : id == IC_BAT ? P_BAT : P_TEMP;
    pop.l = id == IC_VOL ? 190 : id == IC_REDE ? (rede_varias() ? 420 : rd_tem && tb.rede ? 376 : 190) : id == IC_BAT ? 300 : 220;
    pop.a = id == IC_VOL ? 80 : id == IC_REDE ? (rede_varias() ? RM_Y0 + RM_FILA * nrl + 34 : tb.rede ? 146 : 44) : id == IC_BAT ? 132 :
            (bandeja_limitada_termica() ? 62 : 44);
    int L = largura_barra();
    pop.x = icone_x(id) + IC_L / 2 - pop.l / 2;
    if (pop.x > L - pop.l - 6) pop.x = L - pop.l - 6;
    if (pop.x < 2) pop.x = 2;
    pop.y = cfg[BC_POSICION] == BC_POS_ABAJO ? barra_y0() - pop.a - 1 : barra_y0() + g.alt + 1;   /* D361: hacia arriba con la barra abajo */
    pop.arrasta = false;
    sujar_painel();
    if (id == IC_REDE && rede_varias()) {   /* D604: lo que lista, para las pruebas */
        char l[96];
        int k = 0;
        for (int i = 0; i < nrl && k < (int)sizeof l - 16; i++)
            k += snformatar(l + k, sizeof l - (uint32_t)k, " %s%s", rl[i].nome, rl[i].principal ? "*" : "");
        klog("[GUI] bandeja: red con %d interfaces:%s\n", nrl, l);
    }
    klog("[GUI] bandeja: painel %s aberto em (%d,%d) %dx%d\n", id == IC_VOL ? "volume" : id == IC_REDE ? "rede"
         : id == IC_BAT ? "bateria" : "temperatura",
         pop.x, pop.y, pop.l, pop.a);
}

/* Recorta un texto para que quepa en "px" píxeles, terminando en ".." si lo cortó. */
static void texto_cabe(char *t, int px)
{
    int cabe = px / 8, n = (int)txt_tamanho(t);
    if (n <= cabe) return;
    t[cabe] = 0;
    if (cabe >= 4) t[cabe - 1] = t[cabe - 2] = '.';
}

static void linha_painel(superficie_t *s, int y, const char *rot, const char *val)
{
    char t[96];
    snformatar(t, sizeof t, "%s%s", rot, val);
    texto_cabe(t, pop.l - 24);
    sup_texto(s, pop.x + 12, pop.y + y, t, 0xD8DEE4);
}

static void botao_painel(superficie_t *s, int x, int y, int l, int a, const char *t, bool marcado)
{
    sup_retangulo(s, x, y, l, a, marcado ? COR_FOCO : COR_BOTAO_BAND);
    sup_moldura(s, x, y, l, a, COR_PAINEL_BORDA);
    sup_texto(s, x + 6, y + (a - 16) / 2, t, 0xFFFFFF);
}

/* D604: el estado de una fila del panel con varias interfaces. */
static const char *rm_estado(int i)
{
    const rede_linha_t *l = &rl[i];
    if (l->vpn) return l->enlace ? _("conectada") : _("esperando al servidor");
    if (l->wifi) {
        uint32_t e = rlw[i].estado;
        if (e == WIFI_CONECTADO) return l->ip ? _("conectada") : _("pidiendo dirección (DHCP)...");
        if (e == WIFI_CONECTANDO || e == WIFI_SAUDACAO) return _("conectando...");
        if (rlw[i].buscando) return _("buscando redes...");
        if (e == WIFI_PRONTO) return _("sin conectar");
        if (e == WIFI_INICIANDO) return _("iniciando...");
        if (e == WIFI_SEM_FIRMWARE) return _("falta el firmware");
        return _("no funciona (wifi adaptadores)");
    }
    if (l->desativada) return _("desactivada");
    if (!l->ligada) return _("sin driver");
    if (!l->enlace) return _("sin enlace");
    return l->ip ? _("conectada") : _("pidiendo dirección (DHCP)...");
}

static const char *rm_botao(int i)
{
    if (rl[i].vpn) return _("VPN...");
    if (rl[i].wifi) return rlw[i].estado == WIFI_CONECTADO || rlw[i].estado == WIFI_CONECTANDO || rlw[i].estado == WIFI_SAUDACAO
                           ? _("Desconectar") : _("Redes...");
    return _("Renovar IP");
}

static void painel_red_varias(superficie_t *s)
{
    char t[96], ip[20];
    sup_texto(s, pop.x + 12, pop.y + 8, _("Red: interfaces"), 0xFFFFFF);
    for (int i = 0; i < nrl; i++) {
        const rede_linha_t *l = &rl[i];
        int y = pop.y + RM_Y0 + RM_FILA * i;
        if (l->principal) sup_retangulo(s, pop.x + 4, y - 2, pop.l - 8, RM_FILA - 4, COR_BOTAO_BAND);
        const char *tipo = l->vpn ? _("VPN") : l->wifi ? "Wi-Fi" : _("Cable");
        if (l->wifi && rlw[i].ssid[0])
            snformatar(t, sizeof t, "%s%s  %s: %s (%u %%)", l->principal ? "» " : "", l->nome, tipo, rlw[i].ssid, rlw[i].qual);
        else snformatar(t, sizeof t, "%s%s  %s", l->principal ? "» " : "", l->nome, tipo);
        texto_cabe(t, pop.l - 36 - RM_BTN_L);
        sup_texto(s, pop.x + 12, y, t, l->principal ? 0xFFFFFF : 0xD8DEE4);
        ip_texto(ip, sizeof ip, l->ip);
        snformatar(t, sizeof t, "%s%s%s%s", rm_estado(i), l->ip ? ", " : "", l->ip ? ip : "",
                   l->principal ? (l->vpn ? _(" - lleva la ruta por defecto") : _(" - principal")) : "");
        texto_cabe(t, pop.l - 36 - RM_BTN_L);
        sup_texto(s, pop.x + 12, y + 16, t, COR_MIN_TEXTO);
        botao_painel(s, pop.x + pop.l - 12 - RM_BTN_L, y + 6, RM_BTN_L, 20, rm_botao(i), false);
    }
    botao_painel(s, pop.x + 12, pop.y + pop.a - 30, 170, 20, _("Ventana de red..."), false);
}

static void red_varias_clique(int rx, int ry)
{
    if (ry >= pop.a - 30 && ry < pop.a - 10 && rx >= 12 && rx < 12 + 170) {
        painel_fechar();
        char *argv[4] = { "configuracion", "--ventana", "interfaces", NULL };
        klog("[GUI] bandeja: rede -> ventana de red (interfaces)\n");
        gui_abrir_unico("configuracion", "/bin/configuracion", 3, argv);
        return;
    }
    int i = (ry - RM_Y0) / RM_FILA;
    if (ry < RM_Y0 || i < 0 || i >= nrl) return;
    int by = RM_Y0 + RM_FILA * i + 6;
    if (rx < pop.l - 12 - RM_BTN_L || rx >= pop.l - 12 || ry < by || ry >= by + 20) return;
    rede_linha_t *l = &rl[i];
    if (l->vpn) {
        painel_fechar();
        char *argv[3] = { "wg", "--ventana", NULL };
        klog("[GUI] bandeja: rede %s -> ventana de la VPN\n", l->nome);
        gui_abrir_unico("wg", "/bin/wg", 2, argv);
    } else if (l->wifi && (rlw[i].estado == WIFI_CONECTADO || rlw[i].estado == WIFI_CONECTANDO || rlw[i].estado == WIFI_SAUDACAO)) {
        klog("[GUI] bandeja: rede %s -> desconectar\n", l->nome);
        wifi_desconectar_n(l->wslot);
        gui_aviso(_("Desconectando el Wi-Fi..."));
    } else if (l->wifi) {
        painel_fechar();
        static char nome[8];
        txt_copia_n(nome, l->nome, sizeof nome);
        char *argv[5] = { "wifi", "-i", nome, "--ventana", NULL };
        klog("[GUI] bandeja: rede %s -> ventana de redes\n", l->nome);
        gui_abrir_unico("wifi", "/bin/wifi", 4, argv);
    } else {
        klog("[GUI] bandeja: rede %s -> renovar DHCP\n", l->nome);
        rede_renovar_dhcp_de(l->nome);
        gui_aviso(_("Renovando el DHCP..."));
    }
}

static void painel_desenhar(superficie_t *s)
{
    sup_retangulo(s, pop.x + 3, pop.y + 3, pop.l, pop.a, 0x0A0E12);   /* sombra */
    sup_retangulo(s, pop.x, pop.y, pop.l, pop.a, COR_PAINEL);
    sup_moldura(s, pop.x, pop.y, pop.l, pop.a, COR_PAINEL_BORDA);
    sup_retangulo(s, pop.x + 1, pop.y + 1, pop.l - 2, 2, COR_LINHA);
    char t[96], ip[20];
    if (pop.tipo == P_VOL) {
        snformatar(t, sizeof t, "%d %%", tb.mudo ? 0 : tb.vol);
        sup_texto(s, pop.x + 12, pop.y + 10, _("Volumen"), 0xFFFFFF);
        sup_texto(s, pop.x + pop.l - 12 - texto_largura(t), pop.y + 10, t, 0xD8DEE4);
        int sl = pop.l - 2 * VOL_SX;
        sup_retangulo(s, pop.x + VOL_SX, pop.y + VOL_SY, sl, VOL_SA, COR_TRILHO);
        sup_moldura(s, pop.x + VOL_SX, pop.y + VOL_SY, sl, VOL_SA, COR_PAINEL_BORDA);
        int fill = tb.vol * sl / 100;
        if (fill > 0) sup_retangulo(s, pop.x + VOL_SX, pop.y + VOL_SY, fill, VOL_SA, tb.mudo ? COR_ICO_CINZA : 0x14A055);
        sup_retangulo(s, pop.x + VOL_SX + fill - 3, pop.y + VOL_SY - 5, 7, 16, 0xE8EEF4);
        sup_moldura(s, pop.x + VOL_SX + fill - 3, pop.y + VOL_SY - 5, 7, 16, 0x4A5E70);
        /* "Silenciar" con su casilla */
        sup_retangulo(s, pop.x + VOL_SX, pop.y + BTN_Y, pop.l - 2 * VOL_SX, BTN_A, COR_BOTAO_BAND);
        sup_moldura(s, pop.x + VOL_SX, pop.y + BTN_Y, pop.l - 2 * VOL_SX, BTN_A, COR_PAINEL_BORDA);
        sup_retangulo(s, pop.x + VOL_SX + 5, pop.y + BTN_Y + 3, 12, 12, COR_TRILHO);
        sup_moldura(s, pop.x + VOL_SX + 5, pop.y + BTN_Y + 3, 12, 12, 0x8A96A2);
        if (tb.mudo) sup_retangulo(s, pop.x + VOL_SX + 8, pop.y + BTN_Y + 6, 6, 6, COR_ICO_ERRO);
        sup_texto(s, pop.x + VOL_SX + 24, pop.y + BTN_Y + 1, _("Silenciar"), 0xFFFFFF);
    } else if (pop.tipo == P_RED && rede_varias()) {
        painel_red_varias(s);
    } else if (pop.tipo == P_RED) {
        sup_texto(s, pop.x + 12, pop.y + 10, _("Red"), 0xFFFFFF);
        if (!tb.rede) {
            sup_texto(s, pop.x + 12, pop.y + 26, _("Sin tarjeta de red"), COR_MIN_TEXTO);
            return;
        }
        const char *est = rd.desativada ? _("Desactivada") : !rd.cabo ? (bandeja_wifi() ? _("Wi-Fi sin conectar") : _("Cable desconectado"))
                        : rd.ip ? (rd.metodo == REDE_POR_DHCP ? _("Conectado (DHCP)") : _("Conectado (fija)"))
                        : (rd.dhcp_estado == 1 || rd.dhcp_estado == 2) ? _("Buscando dirección (DHCP)...") : _("Sin dirección IP");
        if (bandeja_wifi()) {
            /* D220: WEP y TKIP, con el aviso de que no protegen (o protegen poco) */
            if (wf.estado == WIFI_CONECTADO)
                snformatar(t, sizeof t, "%s (%u %%)%s", wf.ssid, wf.qualidade,
                           wf.seguranca == WIFI_WEP ? _(" WEP: INSEGURA") : (wf.detalhe & WIFI_DET_TKIP) ? _(" TKIP: débil") :
                           wf.seguranca == WIFI_WPA3 ? " WPA3" : "");
            else snformatar(t, sizeof t, _("sin conectar (clic para ver las redes)"));
            linha_painel(s, 28, "Wi-Fi: ", t);
        } else {
            snformatar(t, sizeof t, "%s (%s)", rd.descricao[0] ? rd.descricao : "eth0", rd.driver[0] ? rd.driver : _("sin driver"));
            linha_painel(s, 28, _("Tarjeta: "), t);
        }
        linha_painel(s, 44, _("Estado: "), est);
        ip_texto(ip, sizeof ip, rd.ip);
        linha_painel(s, 60, "IP: ", rd.ip ? ip : "-");
        ip_texto(ip, sizeof ip, rd.roteador);
        linha_painel(s, 76, _("Puerta de enlace: "), rd.roteador ? ip : "-");
        ip_texto(ip, sizeof ip, rd.dns);
        linha_painel(s, 92, "DNS: ", rd.dns ? ip : "-");
        botao_painel(s, pop.x + 12, pop.y + pop.a - 30, RED_BTN_L, 20, _("Renovar DHCP"), false);
    } else if (pop.tipo == P_BAT) {
        const info_bateria_t *b = &tb.bat;
        bool carga = (b->estado & BATERIA_CARREGANDO) != 0;
        sup_texto(s, pop.x + 12, pop.y + 10, _("Batería"), 0xFFFFFF);
        if (b->porcentagem >= 0) snformatar(t, sizeof t, "%d %%", b->porcentagem);
        else snformatar(t, sizeof t, "?");
        sup_texto(s, pop.x + pop.l - 12 - texto_largura(t), pop.y + 10, t, 0xD8DEE4);
        int sl = pop.l - 2 * VOL_SX;   /* la barra del nivel, como la del volumen pero sin tirador */
        sup_retangulo(s, pop.x + VOL_SX, pop.y + 32, sl, 8, COR_TRILHO);
        sup_moldura(s, pop.x + VOL_SX, pop.y + 32, sl, 8, COR_PAINEL_BORDA);
        if (b->porcentagem > 0)
            sup_retangulo(s, pop.x + VOL_SX + 1, pop.y + 33, (sl - 2) * b->porcentagem / 100, 6,
                          b->porcentagem < BAT_COR_AVISO && !carga ? COR_BAT_BAIXA : 0x14A055);
        const char *est = carga ? _("Cargando") : (b->estado & BATERIA_DESCARREGANDO) ? _("Descargando")
                        : b->adaptador == 2 ? _("Cargada (enchufado)") : _("En reposo");
        linha_painel(s, 48, _("Estado: "), (b->estado & BATERIA_CRITICA) ? _("Crítica") : est);
        char tm[24];
        bateria_texto_tempo(b->minutos, tm, sizeof tm);
        linha_painel(s, 64, carga ? _("Para llenarse: ") : _("Tiempo restante: "), tm[0] ? tm : "-");
        linha_painel(s, 80, _("Cargador: "), b->adaptador == 2 ? _("enchufado") : b->adaptador == 1 ? _("desenchufado") : _("no se sabe"));
        const char *u = b->unidade_ma ? "mAh" : "mWh";
        if (b->restante != BATERIA_DESCONHECIDO && b->total != BATERIA_DESCONHECIDO)
            snformatar(t, sizeof t, "%u de %u %s", b->restante, b->total, u);
        else snformatar(t, sizeof t, "-");
        linha_painel(s, 96, _("Capacidad: "), t);
        snformatar(t, sizeof t, "%s%s%s", b->modelo[0] ? b->modelo : "-", b->fabricante[0] ? ", " : "", b->fabricante);
        linha_painel(s, 112, _("Modelo: "), t);
    } else {
        sup_texto(s, pop.x + 12, pop.y + 10, _("Temperatura de la CPU"), 0xFFFFFF);
        snformatar(t, sizeof t, "%d °C", tb.temp_mc / 1000);
        sup_texto(s, pop.x + 12, pop.y + 26, t, cor_temp());
        if (bandeja_limitada_termica()) sup_texto(s, pop.x + 12, pop.y + 42, _("Limitada por temperatura"), COR_TEMP_ALTA);
    }
}

bool barra_popup_visivel(void) { return pop.tipo || dica.ic >= 0; }   /* D195 */

void barra_popup_desenhar(superficie_t *s)
{
    if (pop.tipo) painel_desenhar(s);
    else if (dica.ic >= 0) {
        sup_retangulo(s, dica.x, dica.y, dica.l, 18, 0x10161C);
        sup_moldura(s, dica.x, dica.y, dica.l, 18, COR_PAINEL_BORDA);
        sup_texto(s, dica.x + 5, dica.y + 1, dica.t, 0xE8EEF4);
    }
}

/* ---- volumen */

static void volume_mudou(void)   /* tras tocar el volumen: vuelve a leer y ensucia lo que se ve */
{
    tb.hash = bandeja_ler();
    sujar_bandeja();
    sujar_painel();
    if (dica.ic == IC_VOL) { dica_texto(IC_VOL, dica.t, sizeof dica.t); sujar_dica(); }
}

static void volume_ajustar(int delta)
{
    if (tb.som != AUDIO_FUNCIONANDO) return;
    int v = tb.vol + delta;
    audio_mestre_definir(v < 0 ? 0 : v > 100 ? 100 : v, delta > 0 ? 0 : -1);
    volume_mudou();
}

static void volume_do_x(int mx)
{
    int sl = pop.l - 2 * VOL_SX;
    int v = (mx - (pop.x + VOL_SX)) * 100 / sl;
    v = v < 0 ? 0 : v > 100 ? 100 : v;
    if (v != tb.vol || tb.mudo) {
        audio_mestre_definir(v, v > 0 ? 0 : -1);
        volume_mudou();
    }
}

bool barra_roda(int x, int y, int dz)
{
    bool no_painel = pop.tipo == P_VOL && x >= pop.x && x < pop.x + pop.l && y >= pop.y && y < pop.y + pop.a;
    if (!no_painel && icone_em(x, y) != IC_VOL) return false;
    volume_ajustar(dz > 0 ? -5 : 5);   /* dz > 0: roda hacia abajo */
    return true;
}

/* ---- ratón y teclado con el panel abierto */

bool barra_popup_mouse(int x, int y, unsigned botoes, unsigned mudaram)
{
    if (!pop.tipo) return false;
    bool dentro = x >= pop.x && x < pop.x + pop.l && y >= pop.y && y < pop.y + pop.a;
    bool esq = (botoes & BOTAO_ESQUERDO) != 0;
    if (pop.arrasta) {
        if (!esq) { pop.arrasta = false; klog("[GUI] bandeja: volume solto em %d%%\n", tb.vol); }
        else volume_do_x(x);
        return true;
    }
    if (!(mudaram & botoes)) return dentro && mudaram != 0;   /* sólo se movió o soltó: no molesta fuera */
    if (!dentro) { painel_fechar(); klog("[GUI] bandeja: painel fechado\n"); return true; }
    if (!(mudaram & BOTAO_ESQUERDO)) return true;
    int rx = x - pop.x, ry = y - pop.y;
    if (pop.tipo == P_VOL) {
        if (ry >= VOL_SY - 6 && ry < VOL_SY + VOL_SA + 6 && rx >= VOL_SX - 4 && rx < pop.l - VOL_SX + 4) {
            pop.arrasta = true;
            volume_do_x(x);
        } else if (ry >= BTN_Y && ry < BTN_Y + BTN_A) {
            audio_mestre_definir(-1, !tb.mudo);
            klog("[GUI] bandeja: silencio %s\n", !tb.mudo ? "ligado" : "desligado");
            volume_mudou();
        }
    } else if (pop.tipo == P_RED && rede_varias()) {
        red_varias_clique(rx, ry);
    } else if (pop.tipo == P_RED && tb.rede && rx >= 12 && rx < 12 + RED_BTN_L && ry >= pop.a - 30 && ry < pop.a - 10) {
        klog("[GUI] bandeja: renovar DHCP\n");
        rede_renovar_dhcp();
        gui_aviso(_("Renovando el DHCP..."));
    }
    return true;
}

bool barra_popup_tecla(int t)
{
    if (!pop.tipo) return false;
    if (t == TECLA_ESC) { painel_fechar(); return true; }
    if (pop.tipo == P_VOL) {
        if (t == TECLA_ESQUERDA || t == TECLA_BAIXO) { volume_ajustar(-5); return true; }
        if (t == TECLA_DIREITA || t == TECLA_CIMA) { volume_ajustar(5); return true; }
    }
    painel_fechar();   /* otra tecla: el panel se va y la tecla sigue su camino */
    return false;
}

static void bandeja_clicar(int id)
{
    if (id == IC_VOL && tb.som != AUDIO_FUNCIONANDO) { gui_aviso(_("No hay tarjeta de sonido.")); return; }
    if (id == IC_REDE && bandeja_wifi() && !rede_varias()) {   /* D354: el icono Wi-Fi abre la ventana de redes (sin ser root); D604: con una sola */
        painel_fechar();
        char *argv[3] = { "wifi", "--ventana", NULL };
        klog("[GUI] bandeja: wifi -> ventana de redes\n");
        gui_abrir_unico("wifi", "/bin/wifi", 2, argv);
        return;
    }
    if (id == IC_DAV) {   /* D485: Configuración > Unidades de red */
        painel_fechar();
        char *argv[4] = { "configuracion", "--ventana", "unidades-red", NULL };
        klog("[GUI] bandeja: dav -> unidades de red\n");
        gui_abrir_unico("configuracion", "/bin/configuracion", 3, argv);
        return;
    }
    if (id == IC_ABU) {   /* D542: pasa Abubilla al frente (o la abre) */
        painel_fechar();
        char *argv[2] = { "abubilla", NULL };
        klog("[GUI] bandeja: abubilla\n");
        gui_abrir_unico("abubilla", "/apps/bin/abubilla", 1, argv);
        return;
    }
    if (id == IC_LIN) {   /* D575: la ventana de Lince */
        painel_fechar();
        char *argv[3] = { "lince", "--ventana", NULL };
        klog("[GUI] bandeja: lince\n");
        gui_abrir_unico("lince", "/apps/bin/lince", 2, argv);
        return;
    }
    if (id == IC_VPN) {   /* D363: la ventana de la VPN (wg --ventana) */
        painel_fechar();
        char *argv[3] = { "wg", "--ventana", NULL };
        klog("[GUI] bandeja: vpn -> ventana de la VPN\n");
        gui_abrir_unico("wg", "/bin/wg", 2, argv);
        return;
    }
    painel_abrir(id);
}

/* ---- una vez por segundo y al pasar el ratón */

static void bandeja_tique(void)
{
    uint32_t agora = relogio_tiques();
    if (!tb.lido || agora - tb.tique >= TIQUES_POR_SEGUNDO) {
        tb.tique = agora;
        bool tinha_temp = tb.temp_ok, tinha_bat = tb.bat_ok, tinha_vpn = tb.vpn != 0, tinha_dav = tb.dav != 0, tinha_abu = tb.abu >= 0, tinha_lin = tb.lin >= 0;
        uint32_t h = bandeja_ler();
        if (h != tb.hash) {
            tb.hash = h;
            char ip[20];
            ip_texto(ip, sizeof ip, rd.ip);
            /* D515: al registro solo si cambia algo salvo la temperatura y los minutos de batería (si no, el
             * dmesg da la vuelta en minutos) */
            uint32_t hl = 2166136261u;
#define MISTL(v) (hl = (hl ^ (uint32_t)(v)) * 16777619u)
            MISTL(tb.som); MISTL(tb.vol); MISTL(tb.mudo); MISTL(tb.rede); MISTL(rd.ip); MISTL(tb.temp_ok); MISTL(tb.bat_ok);
            MISTL(tb.bat.porcentagem); MISTL(tb.bat.estado); MISTL(tb.bat.adaptador); MISTL(tb.temp_mc / 10000);
#undef MISTL
            if (hl != tb.hash_log || !tb.lido_log) {
            tb.hash_log = hl; tb.lido_log = true;
            klog("[GUI] bandeja: som %d volume %d%s, rede %d ip %s, temp %d, bat %d e%u a%u\n", tb.som, tb.vol,
                 tb.mudo ? " (silencio)" : "", tb.rede, ip, tb.temp_ok ? tb.temp_mc / 1000 : -1,
                 tb.bat_ok ? tb.bat.porcentagem : -1, tb.bat.estado, tb.bat.adaptador);
            }
            if (tinha_temp == tb.temp_ok && tinha_bat == tb.bat_ok && tinha_vpn == (tb.vpn != 0) && tinha_dav == (tb.dav != 0) && tinha_abu == (tb.abu >= 0) && tinha_lin == (tb.lin >= 0)) { sujar_bandeja(); sujar_painel(); }
            else if (tinha_vpn != (tb.vpn != 0) || tinha_dav != (tb.dav != 0) || tinha_abu != (tb.abu >= 0) || tinha_lin != (tb.lin >= 0)) barra_sujar();   /* D363, D485: el candado o la unidad entran o salen */
            else if (pop.tipo == P_BAT && !tb.bat_ok) painel_fechar();   /* se quitó la batería */
            if (dica.ic >= 0) { dica_texto(dica.ic, dica.t, sizeof dica.t); sujar_dica(); }
        }
        /* D192: batería baja, una notificación por bajada (sin ventanas). */
        bool baja = tb.bat_ok && (tb.bat.estado & BATERIA_DESCARREGANDO) && tb.bat.porcentagem >= 0 &&
                    tb.bat.porcentagem < BAT_AVISO;
        if (baja && !tb.bat_avisou) {
            char m[64];
            tb.bat_avisou = true;
            snformatar(m, sizeof m, _("Batería baja: %d %%. Conecta el cargador."), tb.bat.porcentagem);
            klog("[GUI] bandeja: aviso de bateria baja (%d %%)\n", tb.bat.porcentagem);
            gui_aviso(m);
        } else if (!tb.bat_ok || !(tb.bat.estado & BATERIA_DESCARREGANDO) || tb.bat.porcentagem >= BAT_REARMAR) {
            tb.bat_avisou = false;
        }
    }
    int mx, my;
    mouse_posicao(&mx, &my);
    int ic = (pop.tipo || menu_aberto() || !barra_esta_visivel()) ? -1 : icone_em(mx, my);
    if (ic != dica.ic) {
        sujar_dica();
        dica.ic = ic;
        if (ic >= 0) {
            dica_texto(ic, dica.t, sizeof dica.t);
            dica.l = texto_largura(dica.t) + 10;
            int L = largura_barra();
            dica.x = icone_x(ic) + IC_L / 2 - dica.l / 2;
            if (dica.x > L - dica.l - 2) dica.x = L - dica.l - 2;
            if (dica.x < 2) dica.x = 2;
            dica.y = cfg[BC_POSICION] == BC_POS_ABAJO ? barra_y0() - 24 : barra_y0() + g.alt + 2;
            sujar_dica();
            klog("[GUI] bandeja: dica \"%s\"\n", dica.t);
        }
    } else if (ic >= 0) {
        int l = texto_largura(dica.t) + 10;
        if (l != dica.l) { sujar_dica(); dica.l = l; sujar_dica(); }
    }
}

/* INFO_BANDEJA (D114): lo que la bandeja muestra ahora, para pruebas y programas. */
int32_t barra_info_bandeja(uint32_t ptr, uint32_t n)
{
    if (n < sizeof(info_bandeja_t) || !usuario_ok((void *)ptr, sizeof(info_bandeja_t), true)) return ERRO_ENDERECO;
    info_bandeja_t *v = (info_bandeja_t *)ptr;
    memset(v, 0, sizeof *v);
    if (!tb.lido) tb.hash = bandeja_ler();
    v->versao = 2;
    v->som = (unsigned)tb.som;
    v->volume = (unsigned)tb.vol;
    v->silencio = (unsigned)tb.mudo;
    v->rede = (unsigned)tb.rede;
    v->ip = rd.ip;
    v->temp_ok = tb.temp_ok;
    v->temp_mili_c = tb.temp_mc;
    v->limitada = bandeja_limitada_termica();
    v->painel = (unsigned)pop.tipo;
    v->icones = (unsigned)lay.nic;
    v->bateria = tb.bat_ok;
    v->bateria_pct = tb.bat_ok ? tb.bat.porcentagem : -1;
    v->bateria_estado = tb.bat.estado;
    return 0;
}

void barra_desenhar(superficie_t *s)
{
    if (!barra_esta_visivel()) return;
    tema_atualizar();
    calcular();
    /* Una superficie desplazada: dentro, 0 es el borde de arriba de la barra. */
    int y0 = barra_y0();
    superficie_t b = *s;
    b.px = s->px + y0 * s->larg;
    b.alt = g.alt;
    b.cy0 = s->cy0 - y0 < 0 ? 0 : s->cy0 - y0;
    b.cy1 = s->cy1 - y0 > g.alt ? g.alt : s->cy1 - y0;
    if (b.cy1 <= b.cy0) return;
    if (cristal_ativo()) {   /* D662: la barra de cristal: lo de detrás (escritorio y ventanas) desenfocado y teñido */
        cristal_tinte_t t = { COR_BARRA, 176, 56, 0 };
        cristal_pintar(s, CRISTAL_HUECO_BARRA, 0xBA77Au, 0, y0, lay.L, g.alt, janelas_qtd_ordem(), &t);
        s = &b;
    } else {
        s = &b;
        sup_retangulo(s, 0, 0, lay.L, g.alt, COR_BARRA);
    }
    sup_retangulo(s, 0, cfg[BC_POSICION] == BC_POS_ABAJO ? 0 : g.alt - 1, lay.L, 1, COR_LINHA);
    desenhar_inicio(s);
    for (int i = 0; i < lay.nbt; i++) desenhar_tarefa(s, &lay.bt[i]);
    if (lay.mais_x >= 0) desenhar_mais(s);
    bandeja_desenhar(s);
    fuso_data_t d;
    hora_local(&d);
    if (cfg[BC_RELOJ]) {
        char hora[48];
        texto_relogio(hora, sizeof hora, &d, relogio_completo());
        sup_texto(s, lay.relogio_x, TEXTO_Y, hora, tm.texto_foco);
    }
    if (d.minuto != minuto_mostrado || hora_ajustes() != ajustes_vistos) {
        minuto_mostrado = d.minuto;
        ajustes_vistos = hora_ajustes();
        char log[48];
        texto_relogio(log, sizeof log, &d, true);
        klog("[GUI] relogio: %s %s\n", log, d.abrev);
    }
}

/* «Ocultar sola»: la barra aparece al llevar el ratón al borde de la pantalla y se va 0,6 s después de
 * que el ratón la deja (con el menú Inicio, un panel o un menú abiertos no se va). */
static void autoocultar_tique(void)
{
    if (!cfg[BC_AUTOOCULTAR]) { g.visivel = true; return; }
    int mx, my, L, A;
    mouse_posicao(&mx, &my);
    telas_principal_rect(&L, &A);
    bool borde = mx >= 0 && mx < L && (cfg[BC_POSICION] == BC_POS_ABAJO ? my >= A - 1 : my <= 0);
    bool encima = mx >= 0 && mx < L && my >= barra_y0() && my < barra_y0() + g.alt;
    bool segura = inicio_aberto || pop.tipo || menu_aberto();
    uint32_t agora = relogio_tiques();
    bool antes = g.visivel;
    if (!g.visivel) {
        if (borde) { g.visivel = true; g.fora_desde = agora; }
    } else if (encima || segura || borde) {
        g.fora_desde = agora;
    } else if (agora - g.fora_desde >= 60) {
        g.visivel = false;
        if (dica.ic >= 0) { dica.ic = -1; }
    }
    if (antes != g.visivel) {
        klog("[GUI] barra %s\n", g.visivel ? "aparece" : "se oculta");
        barra_sujar();
    }
}

/* A cada tic de la tarea de las ventanas. */
void barra_tique(void)
{
    inicio_painel_tique();   /* D540: la animación del menú Inicio */
    autoocultar_tique();
    bandeja_tique();   /* antes de calcular: el icono de temperatura cambia el ancho */
    calcular();
    uint32_t a = assinatura();
    if (a != assinatura_vista) {
        assinatura_vista = a;
        barra_sujar();
        registrar();
    }
    if (!barra_esta_visivel() || !cfg[BC_RELOJ]) return;
    fuso_data_t d;
    hora_local(&d);
    if (d.minuto != minuto_mostrado || hora_ajustes() != ajustes_vistos || (cfg[BC_SEGUNDOS] && d.segundo != seg_mostrado)) {
        seg_mostrado = d.segundo;
        gui_redesenhar(lay.relogio_x - 4, barra_y0(), lay.L - lay.relogio_x + 4, g.alt);
    }
}

/* ------------------------------------------------------------ menú Inicio */

enum { G_ACESSORIOS, G_GRAFICOS, G_INTERNET, G_MULTIMEDIA, G_EDUCACION, G_PROGRAMACION, G_JUEGOS, G_SISTEMA, QTD_GRUPOS };
static const char *const nome_grupo[QTD_GRUPOS] = { N_("Accesorios"), N_("Gráficos"), N_("Internet"), N_("Multimedia"), N_("Educación"), N_("Programación"), N_("Juegos"), N_("Sistema") };

typedef struct {
    const char *nome, *caminho, *argumento, *processo;
    int grupo;
    const desenho_t *icone;
    bool unico;                  /* una sola ventana: si ya está abierta, sólo sube */
} programa_t;

static const programa_t programas[] = {
    { N_("Archivos"),                "/bin/arquivos",    NULL, "arquivos",    G_ACESSORIOS, &arte_icone_arquivos, false },
    { N_("Calculadora"),             "/bin/calculadora", NULL, "calculadora", G_ACESSORIOS, &arte_icone_calculadora, false },
    { N_("Editor de texto"),         "/bin/editor",      NULL, "editor",      G_ACESSORIOS, &arte_icone_editor, false },
    { N_("Recortes"),                "/bin/recortes",    NULL, "recortes",    G_ACESSORIOS, &arte_mini_recortes, true },   /* D125, D139 */
    { N_("Iconos"),                  "/bin/icones",      NULL, "icones",      G_ACESSORIOS, &arte_mini_icones, false },  /* D135, D139 */
    { N_("Música"),                  "/apps/bin/musica",      NULL, "musica",      G_ACESSORIOS, &arte_mini_musica, false },
    { N_("MIDI"),                    "/bin/midi",        NULL, "midi",        G_ACESSORIOS, &arte_mini_musica, false },   /* D190 */
    { N_("Sintonía (reproductor)"),  "/apps/bin/sintonia", NULL, "sintonia",  G_MULTIMEDIA, &arte_mini_musica, false },   /* D225: en /apps (D194); sólo si está */
    { N_("Markdown"),                "/bin/markdown",    NULL, "markdown",    G_ACESSORIOS, &arte_mini_markdown, false },
    { N_("Visor de registros"),      "/bin/visorlogs",   NULL, "visorlogs",   G_SISTEMA,    &arte_mini_visorlogs, false },   /* D463: registro del kernel y archivos de registro, en vivo */
    { N_("Ayuda"),                   "/bin/ayuda-gui",   NULL, "ayuda-gui",   G_SISTEMA,    &arte_mini_ayuda, true },   /* D455: la ayuda de SaguiOS (F1 en el escritorio) */
    { N_("Mico (editor de código)"), "/apps/bin/mico",        NULL, "mico",        G_ACESSORIOS, &arte_mini_mico, false },
    { N_("VisualPythonS (diseñador)"), "/apps/bin/python", "/lib/python/vps/disenador.py", "vps", G_ACESSORIOS, &arte_mini_vps, false },   /* D297: melhoria 123 */
    { N_("Explorador SQLite"), "/apps/bin/python", "/lib/python/basedatos/explorador_sqlite.py", "exploradorsqlite", G_ACESSORIOS, &arte_mini_exploradorsqlite, false },   /* D333: melhoria 131 (antes D304, 127) */
    { N_("Explorador lite-monkey"), "/apps/bin/python", "/lib/python/basedatos/explorador_litemonkey.py", "exploradorlmk", G_ACESSORIOS, &arte_mini_exploradorlmk, false },   /* D333: melhoria 131 */
    { N_("Pluma (procesador de textos)"), "/apps/bin/pluma", NULL, "pluma",      G_ACESSORIOS, &arte_mini_pluma, false },   /* D291: melhoria 116 */
    { N_("Traductor"),               "/apps/bin/traductor", NULL, "traductor", G_ACESSORIOS, &arte_mini_pluma, false },   /* D335: mejora 133 */
    { N_("Macaco (hoja de cálculo)"), "/apps/bin/macaco",    NULL, "macaco",      G_ACESSORIOS, &arte_mini_macaco, false },   /* D142: melhoria 078 */
    { N_("Tucán (presentaciones)"),  "/apps/bin/tucan",      NULL, "tucan",       G_ACESSORIOS, &arte_mini_tucan, false },    /* D369: junto a Pluma y Macaco */
    { N_("Arara (diagramas)"),       "/apps/bin/arara",       NULL, "arara",       G_ACESSORIOS, &arte_mini_arara, false },    /* D465: diagramas al estilo de Visio, junto a Pluma, Macaco y Tucán */
    { N_("Quati (maquetación)"),     "/apps/bin/quati",       NULL, "quati",       G_ACESSORIOS, &arte_mini_quati, false },    /* D496: maquetación al estilo de Publisher, con PDF de calidad */
    { N_("Paint"),                   "/apps/bin/paint",       NULL, "paint",       G_GRAFICOS,   &arte_icone_paint, false },
    { N_("Visor de imágenes"),       "/bin/visor",       NULL, "visor",       G_GRAFICOS,   &arte_icone_visor, false },
    { N_("PlanoMini (CAD 2D)"),      "/apps/bin/planomini",   NULL, "planomini",   G_GRAFICOS,   &arte_mini_planomini, false },   /* D312: mejora 129 */
    { N_("Visor de PDF"),            "/apps/bin/visorpdf",    NULL, "visorpdf",    G_ACESSORIOS, &arte_mini_visorpdf, false },  /* D139: melhoria 059 */
    { N_("Reproductor de vídeo"),    "/apps/bin/reproductor", NULL, "reproductor", G_GRAFICOS,   &arte_mini_video, false },      /* D139: melhoria 048 */
    { N_("Grabadora de sonido"),     "/apps/bin/grabadora",   NULL, "grabadora",   G_MULTIMEDIA, &arte_mini_musica, false },   /* D292: micrófono */
    { N_("Conversor de audio"),      "/apps/bin/convertir-audio", NULL, "convertir-audio", G_MULTIMEDIA, &arte_mini_musica, false },   /* D339: MP3, FLAC y WAV */
    { N_("Cámara"),                  "/apps/bin/camara",      NULL, "camara",      G_GRAFICOS,   &arte_mini_video, false },      /* D277: cámaras UVC y fuente de prueba */
    { N_("Cipó (navegador)"),        "/apps/bin/cipo",        NULL, "cipo",        G_INTERNET,   &arte_mini_cipo, false },
    { N_("GebraMini (geometría dinámica)"), "/apps/bin/gebramini", NULL, "gebramini", G_EDUCACION, &arte_mini_gebramini, false },   /* D309: mejora 128 */
    { N_("Jabuti (programar jugando)"), "/apps/bin/jabuti",    NULL, "jabuti",     G_EDUCACION,  &arte_mini_jabuti, false },     /* D377: programación con bloques para niños */
    { N_("Laboratorio de C"),        "/apps/bin/labc",        NULL, "labc",        G_EDUCACION,  &arte_mini_mico, false },   /* D414: editor, compilador (libtcc) y ejemplos para aprender C; en /apps, sólo si está */
    { N_("Actividades JClic"),       "/apps/bin/jclic",       NULL, "jclic",       G_EDUCACION,  &arte_mini_jclic, false },        /* D185: visor de actividades educativas */
    { N_("Actividades JClic (bajar)"), "/apps/bin/jclicbajar", NULL, "jclicbajar", G_EDUCACION,  &arte_mini_jclicbajar, true },   /* D185: descargador del repositorio del XTEC */
#ifndef SAGUI_SEM_GPL   /* D184: ni el nombre en la variante sin GPL (la auditoría h81 busca las marcas) */
    { N_("NetSurf (navegador)"),     "/apps/bin/netsurf", NULL, "netsurf",    G_INTERNET,   &arte_mini_netsurf, false },  /* D184, D194: en /apps; sólo si está */
#endif
    { N_("Sagui Atrapa Bananas"),    "/apps/bin/banana",      NULL, "banana",      G_JUEGOS,     &arte_icone_banana, false },
    { N_("Solitario Spider"),        "/apps/bin/spider",      NULL, "spider",      G_JUEGOS,     &arte_mini_spider, false },   /* D173 */
    { N_("Buscaminas"),              "/apps/bin/buscaminas",  NULL, "buscaminas",  G_JUEGOS,     &arte_mini_buscaminas, false },   /* D248 */
    { N_("Snake"),                   "/apps/bin/snake",       NULL, "snake",       G_JUEGOS,     &arte_mini_snake, false },   /* D463: la serpiente; en /apps, sólo si está */
    { N_("AoEN"),                    "/apps/bin/aoen",        NULL, "aoen",        G_JUEGOS,     &arte_mini_aoen, false },   /* D382: estrategia en tiempo real; en /apps, sólo si está */
    { N_("Cube"),                    "/apps/bin/cube",  NULL, "cube",         G_JUEGOS,     &arte_mini_cube, false },   /* D543: motor y juego de Wouter van Oortmerssen (zlib); en /apps, solo si esta; datos en /jogos */
    { N_("Cube (pantalla completa)"), "/apps/bin/cube", "--pantalla-completa", "cube-cheia", G_JUEGOS, &arte_mini_cube, false },   /* D543 */
    { N_("Cube: descargar los datos originales"), "/apps/bin/cube", "--descargar", "cube-descargar", G_JUEGOS, &arte_mini_cube, false },   /* D543 (ampliación): la oferta sale solo la primera vez; esto la deja a mano */
    { N_("Brumacanto"),              "/apps/bin/brumacanto",  NULL, "brumacanto",  G_JUEGOS,     &arte_mini_brumacanto, false },   /* D444: juego de vóxeles con OpenGL ES 1.1 (MIT); en /apps, sólo si está */
    { N_("Micropolis"),              "/apps/bin/micropolis",  NULL, "micropolis",  G_JUEGOS,     &arte_mini_micropolis, false },
#ifndef SAGUI_SEM_GPL   /* OpenRCT2 es GPL: ni el nombre ni su icono en la variante sin GPL (h81) */
    { N_("OpenRCT2"),                "/apps/bin/openrct2",    NULL, "openrct2",    G_JUEGOS,     &arte_mini_recreativa, false },   /* D671: parques de atracciones; necesita los datos del RCT2 en /jogos/RCT2; en /apps, solo si esta */
#endif
    { N_("raylib: ejemplos"),        "/apps/bin/raylib",      NULL, "raylib",      G_PROGRAMACION, &arte_mini_raylib, false },   /* D639: la biblioteca de juegos (zlib) y sus ejemplos oficiales; el lanzador está en /apps, sólo si está */
    { N_("rFXGen (efectos de sonido)"), "/apps/bin/rfxgen",   NULL, "rfxgen",     G_MULTIMEDIA, &arte_mini_musica, false },   /* D639: generador de efectos de sonido hecho con raylib y raygui (zlib); en /apps, sólo si está */
    { N_("Capibara: editor"),        "/apps/bin/capibara-editor", NULL, "capibara-editor", G_PROGRAMACION, &arte_mini_capibara_editor, false },   /* D460: el editor del motor de juegos Capibara; en /apps, sólo si está */
    { N_("Capibara: plataformas"),   "/apps/bin/capibara", "/apps/capibara/plataformas", "capibara",  G_JUEGOS,     &arte_mini_capibara, false },   /* D452: motor de juegos 2D con guiones en Lua (MIT); ejemplo; en /apps, sólo si está */
    { N_("Capibara: escuadrón"),     "/apps/bin/capibara", "/apps/capibara/disparos", "capibara-escuadron", G_JUEGOS, &arte_mini_capibara, false },   /* D452: el segundo ejemplo */
#ifndef SAGUI_SEM_GPL   /* D184: la h81 encontraba «OpenTyrian» en el kernel sin GPL */
    { N_("OpenTyrian"),              "/apps/bin/opentyrian",  NULL, "opentyrian",  G_JUEGOS,     &arte_mini_tyrian, false },   /* D180: sólo si está en la imagen (no en la variante sin GPL) */
    { N_("OpenTyrian (pantalla completa)"), "/apps/bin/opentyrian", "--pantalla-completa", "opentyrian-cheia", G_JUEGOS, &arte_mini_tyrian, false },   /* D204 */
    { N_("Freeciv"),                 "/apps/bin/freeciv-sdl2", NULL, "freeciv",  G_JUEGOS,     &arte_mini_freeciv, false },   /* D374: en /apps; sólo si está */
    { N_("OpenTTD"),                 "/apps/bin/openttd", NULL, "openttd",    G_JUEGOS,     &arte_mini_recreativa, false },   /* D375: paquete aparte (GPL-2.0 solo), se instala en /apps; sólo si está */
    { N_("OpenJazz"),                "/apps/bin/openjazz", NULL, "openjazz",  G_JUEGOS,     &arte_mini_openjazz, false },   /* D228: en /apps; sólo si está */
    { N_("OpenJazz (pantalla completa)"), "/apps/bin/openjazz", "--pantalla-completa", "openjazz-cheia", G_JUEGOS, &arte_mini_openjazz, false },   /* D228 */
    { N_("Command & Conquer"),       "/apps/bin/conquer", NULL, "conquer",    G_JUEGOS,     &arte_mini_conquer, false },   /* D230: Vanilla Conquer, en /apps; sólo si está */
    { N_("Quake"),                   "/apps/bin/quake",  NULL, "quake",       G_JUEGOS,     &arte_mini_quake, false },   /* D229: en /apps; sólo si está */
    { N_("Quake (pantalla completa)"), "/apps/bin/quake", "--pantalla-completa", "quake-cheia", G_JUEGOS, &arte_mini_quake, false },   /* D229 */
    { N_("DOOM"),                    "/apps/bin/chocolate-doom", NULL, "doom", G_JUEGOS,   &arte_mini_doom, false },   /* D383: Chocolate Doom; usa el WAD original de /jogos/DOOM o Freedoom */
    { N_("Freedoom"),                "/apps/bin/chocolate-doom", "--freedoom", "freedoom", G_JUEGOS, &arte_mini_doom, false },   /* D383: DOOM con el contenido libre Freedoom */
    { N_("Luanti"),                  "/apps/bin/luanti",      NULL, "luanti",      G_JUEGOS,     &arte_mini_luanti, false },   /* D675: motor de juegos de bloques (LGPL-2.1); en /apps, solo si esta (imagenes privadas) */
    { N_("Tzar"),                    "/apps/bin/tzar",        NULL, "tzar",        G_JUEGOS,     &arte_mini_tzar, false },   /* D417: Tzar, port en C de ReTzar; datos del juego en /jogos/TZAR */
    { N_("Game Boy (GNUBoy)"),       "/apps/bin/gnuboy", NULL, "gnuboy",      G_JUEGOS,     &arte_mini_gnuboy, false },    /* D235: SDL2-GNUBoy, en /apps; sólo si está */
    { N_("Recreativa (juegos y consolas)"), "/apps/bin/recreativa", NULL, "recreativa", G_JUEGOS, &arte_mini_recreativa, false },   /* D294: el lanzador de juegos de DOS, en /apps; sólo si está */
    { N_("DOSBox"),                  "/apps/bin/dosbox", NULL, "dosbox",      G_JUEGOS,     &arte_mini_dosbox, false },   /* D294: DOSBox 0.74, en /apps; sólo si está */
    { N_("DOSBox (pantalla completa)"), "/apps/bin/dosbox", "--pantalla-completa", "dosbox-cheia", G_JUEGOS, &arte_mini_dosbox, false },   /* D294 */
#endif
    { N_("Sagui 3D"),                "/apps/bin/sagui3d",     NULL, "sagui3d",     G_JUEGOS,     &arte_icone_sagui3d, false },
    { N_("CHIP-8"),                  "/apps/bin/chip8",       NULL, "chip8",       G_JUEGOS,     &arte_icone_chip8, false },
    { N_("ROM de CHIP-8 (bajar)"),   "/apps/bin/python", "/apps/bin/chip8-roms-gui", "python", G_JUEGOS, &arte_icone_chip8, false },   /* D123 */
    { N_("Terminal"),                "/bin/terminal",    NULL, "terminal",    G_SISTEMA,    &arte_icone_terminal, false },
    { N_("Administrador de tareas"), "/bin/tareas",      NULL, "tareas",      G_SISTEMA,    &arte_icone_tarefas, true },
    { N_("Información del PC"),      "/bin/infopc",      NULL, "infopc",      G_SISTEMA,    &arte_mini_infopc, false },
    { N_("Pantalla"),                "/bin/pantalla",    "--ventana", "pantalla", G_SISTEMA, &arte_mini_pantalla, true },
    { N_("Fecha y hora"),            "/bin/zona",        "--ventana", "zona",     G_SISTEMA, &arte_mini_relogio, true },
    { N_("Configuración"),           "/bin/configuracion", NULL, "configuracion", G_SISTEMA, &arte_icone_configuracion, true },
    { N_("Discos"),                  "/bin/discos",      "--ventana", "discos", G_SISTEMA, &arte_icone_discos, true },   /* D121 */
    { N_("Bluetooth"),               "/bin/bluetooth",   "--ventana", "bluetooth", G_SISTEMA, &arte_mini_bluetooth, true },   /* D279 */
    { N_("Instalar SaguiOS"),        "/bin/instalar",    "--ventana", "instalar", G_SISTEMA, &arte_icone_discos, true },   /* D179 */
    { N_("DEBUG-APP (depuración remota)"), "/bin/debug-app", NULL, "debug-app", G_SISTEMA, &arte_mini_infopc, true },   /* D362 */
    { N_("IA (chat)"),               "/apps/bin/ia",          NULL, "ia",          G_ACESSORIOS, &arte_mini_ia, false },        /* D139: D134 */
    { N_("Chat IA"),                 "/apps/bin/chatia",      NULL, "chatia",      G_ACESSORIOS, &arte_mini_chatia, false },    /* D143: janela e contexto */
    { N_("Coruja (calculadora avanzada)"), "/apps/bin/coruja", "-g", "coruja", G_ACESSORIOS, &arte_icone_calculadora, false },   /* D626: ecuaciones, sistemas, integrales, EDO y gráficos */
    { N_("Abubilla"),                "/apps/bin/abubilla",    NULL, "abubilla",    G_INTERNET,   &arte_mini_abubilla, false },  /* D542: mensajería (Matrix) */
    { N_("Benteveo (noticias)"),     "/apps/bin/benteveo",    NULL, "benteveo",    G_INTERNET,   &arte_mini_benteveo, false },  /* D615: lector de noticias RSS y Atom */
    { N_("Lince (GitHub)"),          "/apps/bin/lince",       NULL, "lince",       G_INTERNET,   &arte_mini_lince, false },     /* D575: opcional, deshabilitada de serie */
    { N_("Correo"),                  "/apps/bin/correo",      NULL, "correo",      G_INTERNET,   &arte_mini_correo, false },    /* D146: cliente de correio (082) */
    { N_("Escritorio remoto (VNC)"), "/bin/vnc",         NULL, "vnc",         G_INTERNET,   &arte_mini_pantalla, false },  /* D254: cliente VNC (097); sin icono propio todavía */
};
#define QTD_PROGRAMAS (int)(sizeof programas / sizeof programas[0])

/* D672: el grupo Juegos ya no cabía (el registro del menú lo cortaba y la lista no se podía leer):
 * se clasifica en categorías, que son submenús dentro de Juegos (Inicio > Juegos > Estrategia > AoEN).
 * Por el nombre del proceso, como los preferidos; un juego que no está aquí va a «Otros juegos». */
enum { CJ_ESTRATEGIA, CJ_ACCION, CJ_CLASICOS, CJ_EMULADORES, CJ_OTROS, QTD_CAT_JUEGOS };
static const char *const nome_cat_juego[QTD_CAT_JUEGOS] = { N_("Estrategia y simulación"), N_("Acción y aventura"),
                                                             N_("Clásicos y puzles"), N_("Emuladores y consolas"), N_("Otros juegos") };
static const struct { const char *processo; int cat; } cat_juegos[] = {
    { "aoen", CJ_ESTRATEGIA }, { "micropolis", CJ_ESTRATEGIA },
    { "cube", CJ_ACCION }, { "cube-cheia", CJ_ACCION }, { "cube-descargar", CJ_ACCION },
    { "brumacanto", CJ_ACCION }, { "sagui3d", CJ_ACCION }, { "capibara", CJ_ACCION }, { "capibara-escuadron", CJ_ACCION },
    { "banana", CJ_CLASICOS }, { "spider", CJ_CLASICOS }, { "buscaminas", CJ_CLASICOS }, { "snake", CJ_CLASICOS },
    { "chip8", CJ_EMULADORES }, { "python", CJ_EMULADORES },   /* «python»: ROM de CHIP-8 (bajar) */
#ifndef SAGUI_SEM_GPL   /* D184: los nombres de los juegos GPL ni siquiera en el kernel sin GPL (h81) */
    { "openrct2", CJ_ESTRATEGIA },
    { "tzar", CJ_ESTRATEGIA }, { "conquer", CJ_ESTRATEGIA }, { "freeciv", CJ_ESTRATEGIA }, { "openttd", CJ_ESTRATEGIA },
    { "luanti", CJ_ACCION },
    { "quake", CJ_ACCION }, { "quake-cheia", CJ_ACCION }, { "doom", CJ_ACCION }, { "freedoom", CJ_ACCION },
    { "opentyrian", CJ_ACCION }, { "opentyrian-cheia", CJ_ACCION }, { "openjazz", CJ_ACCION }, { "openjazz-cheia", CJ_ACCION },
    { "gnuboy", CJ_EMULADORES }, { "recreativa", CJ_EMULADORES }, { "dosbox", CJ_EMULADORES }, { "dosbox-cheia", CJ_EMULADORES },
#endif
};

static int categoria_juego(const programa_t *p)
{
    for (int i = 0; i < (int)(sizeof cat_juegos / sizeof cat_juegos[0]); i++)
        if (txt_compara(cat_juegos[i].processo, p->processo) == 0) return cat_juegos[i].cat;
    return CJ_OTROS;
}
#define MAIS_USADOS 4

/* D180: el OpenTyrian es GPL y no va en la variante sin GPL (D109): sin
 * /bin/opentyrian, su entrada no aparece en el menú. D184: lo mismo con
 * NetSurf (GPL, y además solo se compila si se bajaron sus fuentes).
 * D194: las apps de /apps (la partición SAGUI-APPS) sólo salen si su
 * ejecutable está: sin la partición, el menú no las muestra. */
static bool programa_disponivel(const programa_t *p)
{
    /* D617: «Instalar SaguiOS» solo fuera de lo instalado (la cabecera de un disco instalado lleva «SGIN», D179) */
    if (txt_compara(p->caminho, "/bin/instalar") == 0 && cabecalho_boot[144] == 'S' && cabecalho_boot[145] == 'G' &&
        cabecalho_boot[146] == 'I' && cabecalho_boot[147] == 'N') return false;
    if (txt_comeca_com(p->caminho, "/apps/")) return vfs_existe_arquivo(p->caminho);
#ifdef SAGUI_SEM_GPL
    return true;   /* en esta variante la entrada del OpenTyrian ni siquiera existe */
#else
    if (!txt_comeca_com(p->processo, "opentyrian")) return true;   /* D204: también «opentyrian-cheia» */
    return vfs_existe_arquivo(p->caminho);   /* D379: también con la raíz en disco */
#endif
}

/* El nombre del programa (argv[0]): lo que va tras la última barra de la ruta. */
static const char *nome_programa(const char *caminho)
{
    const char *n = caminho;
    for (const char *c = caminho; *c; c++)
        if (*c == '/') n = c + 1;
    return n;
}

/* Cuántas veces abrió cada programa la primera ventana (D065). Desde D540 se guarda por cuenta (inicio_datos.c: inicio.conf),
 * así que los «más usados» sobreviven al reinicio. Sin uso, valen los de la orden de abajo. */
/* Por el nombre del proceso, no por el índice: la tabla crece en el medio (cada
 * programa nuevo entra en su grupo) y un índice fijo apuntaría a otro. */
static const char *const preferidos[MAIS_USADOS] = { "terminal", "arquivos", "editor", "cipo" };

void barra_sessao_nova(void)
{
    idatos_cargar();   /* otra cuenta: sus anclados y sus usos */
}

void barra_janela_criada(const char *processo)
{
    for (int i = 0; i < QTD_PROGRAMAS; i++)
        if (txt_compara(processo, programas[i].processo) == 0) { idatos_usar(programas[i].processo); break; }
}

static int programa_por_processo(const char *proc);

/* Los programas con más usos (hasta max; primero los que se han usado, luego los preferidos) para el panel de columnas. */
static int mais_usados_n(int *v, int max)
{
    int n = 0;
    while (n < max) {
        int melhor = -1;
        for (int i = 0; i < QTD_PROGRAMAS; i++) {
            bool ja = false;
            for (int k = 0; k < n; k++) ja |= v[k] == i;
            if (ja || !programa_disponivel(&programas[i])) continue;
            int u = idatos_uso(programas[i].processo);
            if (u > 0 && (melhor < 0 || u > idatos_uso(programas[melhor].processo))) melhor = i;
        }
        if (melhor < 0) break;
        v[n++] = melhor;
    }
    for (int k = 0; k < MAIS_USADOS && n < max; k++) {   /* con pocos usos, los de siempre */
        int i = programa_por_processo(preferidos[k]);
        bool ja = i < 0;
        for (int q = 0; q < n; q++) ja |= v[q] == i;
        if (!ja) v[n++] = i;
    }
    return n;
}

/* Los MAIS_USADOS programas con más usos; empate (y cero) por el orden de los preferidos. */
static int mais_usados(int *v)
{
    int n = 0;
    while (n < MAIS_USADOS) {
        int melhor = -1, melhor_pref = 99;
        for (int i = 0; i < QTD_PROGRAMAS; i++) {
            bool ja = false;
            for (int k = 0; k < n; k++) ja |= v[k] == i;
            if (ja) continue;
            int pref = 50;
            for (int k = 0; k < MAIS_USADOS; k++) if (txt_compara(preferidos[k], programas[i].processo) == 0) pref = k;
            if (melhor < 0 || idatos_uso(programas[i].processo) > idatos_uso(programas[melhor].processo) || (idatos_uso(programas[i].processo) == idatos_uso(programas[melhor].processo) && pref < melhor_pref)) {
                melhor = i;
                melhor_pref = pref;
            }
        }
        if (melhor < 0) break;
        v[n++] = melhor;
    }
    return n;
}

enum { A_PROGRAMA = 0, A_EJECUTAR = 100, A_PANTALLA, A_ACERCA, A_REINICIAR, A_APAGAR, A_TAREFAS, A_FECHA, A_SAIR, A_TROCAR,
       A_BLOQUEAR, A_CAPTURA, A_USUARIOS, A_VPS = 200, A_AJUSTE = 300, A_CARPETA = 400, A_DOC = 500, A_JANELA = 1000 };   /* D371: A_BLOQUEAR; D540: el resto */
#define VPS_MAX 24   /* aplicaciones generadas por VisualPythonS que caben en el menú (D297) */

static menu_lista_t menu_inicio;

/* D297: las aplicaciones que genera VisualPythonS (mejora 123) viven en /apps/vps/<Nombre>/ (o en
 * /home/vps/<Nombre>/ si no hay partición de apps) con un lanzador.py: cada carpeta que lo tiene
 * es una entrada de «Mis aplicaciones». El menú las lee cada vez que se abre. */
static char vps_ruta[VPS_MAX][NOME_MAX + 16];
static char vps_nombre[VPS_MAX][NOME_MAX];
static int  vps_cuantas;

static bool vps_listar(const char *caminho, int i, entrada_pasta_t *e)
{
    const char *rel;
    montagem_t *m = montagem_de(caminho, &rel);   /* /apps es una partición montada, no el árbol del ramdisk */
    if (m) return m->fs->listar(m->priv, rel, i, e) == 1;
    return vfs_listar(caminho, i, e) == 1;
}

/* "base" es la carpeta real; "vista", como la ve el programa que se lanza (D340: la de la sesión es
 * /home/vps aunque esté en /home/<cuenta>/vps). */
static void vps_buscar(const char *base, const char *vista)
{
    entrada_pasta_t e;
    for (int i = 0; vps_cuantas < VPS_MAX && vps_listar(base, i, &e); i++) {
        if (e.tipo != TIPO_PASTA) continue;
        char l[2 * NOME_MAX + 48];
        snformatar(l, sizeof l, "%s/%s/lanzador.py", base, e.nome);
        if (!vfs_existe_arquivo(l)) continue;
        snformatar(vps_ruta[vps_cuantas], sizeof vps_ruta[0], "%s/%s", vista, e.nome);
        txt_copia_n(vps_nombre[vps_cuantas], e.nome, NOME_MAX);
        vps_cuantas++;
    }
}

static void executar_vps(int n)
{
    char l[2 * NOME_MAX + 32];
    snformatar(l, sizeof l, "%s/lanzador.py", vps_ruta[n]);
    char *argv[3] = { "python", l, NULL };
    int pid = processo_executar("/apps/bin/python", 2, argv, NULL);
    klog("[GUI] inicio -> vps %s (pid %d)\n", l, pid);
    if (pid < 0) gui_aviso(_("No se pudo abrir la aplicación."));
}

/* D540: lo que el menú de columnas puede abrir además de programas (se rellena al abrir el menú). */
typedef struct { const char *nombre, *chave, *claves; } ajuste_t;
static const ajuste_t ajustes[] = {
    { N_("Pantalla"), "tela", N_("resolucion brillo monitor display") },
    { N_("Aceleración gráfica"), "aceleracion", N_("gpu 3d video tarjeta grafica") },
    { N_("Energía y pantalla"), "energia", N_("bateria suspension salvapantallas ahorro apagar pantalla") },
    { N_("Fecha y hora"), "zona", N_("reloj hora zona horaria calendario") },
    { N_("Idioma"), "idioma", N_("language lenguaje espanol ingles portugues") },
    { N_("Usuarios"), "usuarios", N_("cuentas contrasena password") },
    { N_("Colores y fondo"), "escritorio", N_("fondo wallpaper acento escritorio imagen") },
    { N_("Estilos"), "estilos", N_("tema apariencia oscuro claro") },
    { N_("Barra y menú Inicio"), "barra", N_("taskbar inicio menu reloj bandeja") },
    { N_("Fuentes"), "fuentes", N_("tipografia letra texto") },
    { N_("Capturas"), "capturas", N_("pantallazo screenshot imprimir pantalla") },
    { N_("Sonidos del sistema"), "sonidos", N_("avisos efectos sonido") },
    { N_("Cursor del ratón"), "cursores", N_("puntero mouse flecha") },
    { N_("Teclado"), "teclado", N_("distribucion layout idioma teclas") },
    { N_("Mandos"), "mandos", N_("joystick gamepad juegos") },
    { N_("Sonido"), "sonido", N_("volumen audio altavoces microfono") },
    { N_("Impresoras"), "impresoras", N_("imprimir printer impresion") },
    { N_("Interfaces de red"), "interfaces", N_("wifi ethernet internet conexion ip red") },
    { N_("Unidades de red"), "unidades-red", N_("webdav nube carpeta remota") },
    { N_("Publicidad (DNS)"), "red", N_("dns bloqueo anuncios") },
    { N_("VPN (WireGuard)"), "vpn", N_("wireguard tunel privada") },
    { N_("Widgets"), "widgets", N_("reloj escritorio gadgets") },
    { N_("Escritorio remoto"), "vnc", N_("vnc remoto compartir") },
    { N_("IA"), "ia", N_("inteligencia artificial chat modelo") },
    { N_("Kernel"), "kernel", N_("nucleo opciones arranque") },
};
#define AJUSTES_MAX ((int)(sizeof ajustes / sizeof ajustes[0]))
#define CARPETAS_MAX 16
#define DOCS_MAX 40
static int ajuste_indice(const char *chave)
{
    for (int i = 0; i < AJUSTES_MAX; i++) if (txt_compara(ajustes[i].chave, chave) == 0) return i;
    return 0;
}
static char carpeta_ruta[CARPETAS_MAX][CAMINHO_MAX];
static char doc_ruta[DOCS_MAX][IDATOS_RUTA];
static int  doc_prog[DOCS_MAX];

static void executar_programa(const programa_t *p)
{
    char *argv[3] = { (char *)nome_programa(p->caminho), (char *)p->argumento, NULL };
    int argc = p->argumento ? 2 : 1;
    if (p->unico) { gui_abrir_unico(p->processo, p->caminho, argc, argv); return; }
    int pid = processo_executar(p->caminho, argc, argv, NULL);
    klog("[GUI] inicio -> %s (pid %d)\n", p->caminho, pid);
    if (pid < 0) gui_aviso(_("No se pudo abrir el programa."));
}

static void executar_ajudante(const char *argumento)
{
    char *argv[3] = { "ejecutar", (char *)argumento, NULL };
    int pid = processo_executar("/bin/ejecutar", argumento ? 2 : 1, argv, NULL);
    klog("[GUI] inicio -> /bin/ejecutar%s%s (pid %d)\n", argumento ? " " : "", argumento ? argumento : "", pid);
}

const desenho_t *barra_icono_de_programa(const char *caminho)
{
    for (int i = 0; i < QTD_PROGRAMAS; i++) if (txt_compara(programas[i].caminho, caminho) == 0) return programas[i].icone;
    return NULL;
}
bool barra_programa_tem_atajo(int i) { return i >= 0 && i < QTD_PROGRAMAS && area_atajo_existe(programas[i].caminho); }

/* Lo que hace cada acción del menú Inicio (la misma en todos los estilos). */
static void executar_acao(int a)
{
    if (a >= A_PROGRAMA && a < A_PROGRAMA + QTD_PROGRAMAS) executar_programa(&programas[a - A_PROGRAMA]);
    else if (a >= A_VPS && a < A_VPS + VPS_MAX) executar_vps(a - A_VPS);
    else if (a == A_EJECUTAR) executar_ajudante(NULL);
    else if (a == A_PANTALLA) area_abrir_pantalla();
    else if (a == A_ACERCA) {
        char *argv[] = { "sobre-o-sistema", NULL };
        gui_abrir_unico("sobre-o-sistema", "/bin/sobre-o-sistema", 1, argv);
    }
    else if (a == A_REINICIAR) executar_ajudante("--reiniciar");   /* pregunta antes: puede haber algo sin guardar */
    else if (a == A_APAGAR) executar_ajudante("--apagar");         /* D113: también pregunta */
    else if (a == A_SAIR) executar_ajudante("--cerrar-sesion");    /* D340: pregunta (se cierra todo) */
    else if (a == A_TROCAR) executar_ajudante("--cambiar-usuario");
    else if (a == A_BLOQUEAR) sessao_bloquear();   /* D371 */
    else if (a == A_CAPTURA) {   /* D540: una captura de pantalla (el menú ya se cerró) */
        char *argv[] = { "captura", NULL };
        int pid = processo_executar("/bin/captura", 1, argv, NULL);
        klog("[GUI] inicio -> captura (pid %d)\n", pid);
    }
    else if (a == A_USUARIOS) {
        char *argv[] = { "configuracion", "--usuarios", NULL };
        gui_abrir_unico("configuracion", "/bin/configuracion", 2, argv);
    }
    else if (a >= A_AJUSTE && a < A_AJUSTE + AJUSTES_MAX) {   /* D540: una página de Configuración */
        char *argv[] = { "configuracion", "--ventana", (char *)ajustes[a - A_AJUSTE].chave, NULL };
        klog("[GUI] inicio -> configuracion --ventana %s\n", ajustes[a - A_AJUSTE].chave);
        gui_abrir_unico("configuracion", "/bin/configuracion", 3, argv);
    }
    else if (a >= A_CARPETA && a < A_CARPETA + CARPETAS_MAX) {   /* D540: una carpeta en Archivos */
        char *argv[] = { "arquivos", carpeta_ruta[a - A_CARPETA], NULL };
        int pid = processo_executar("/bin/arquivos", 2, argv, NULL);
        klog("[GUI] inicio -> carpeta %s (pid %d)\n", carpeta_ruta[a - A_CARPETA], pid);
    }
    else if (a >= A_DOC && a < A_DOC + DOCS_MAX) {   /* D540: un documento reciente, con el programa que lo abrió */
        int pi = doc_prog[a - A_DOC];
        if (pi >= 0) {
            char *argv[3] = { (char *)nome_programa(programas[pi].caminho), doc_ruta[a - A_DOC], NULL };
            int pid = processo_executar(programas[pi].caminho, 2, argv, NULL);
            klog("[GUI] inicio -> %s %s (pid %d)\n", programas[pi].caminho, doc_ruta[a - A_DOC], pid);
            if (pid < 0) gui_aviso(_("No se pudo abrir el programa."));
        }
    }
    else if (a >= INICIO_ACC_ATAJO && a < INICIO_ACC_ATAJO + QTD_PROGRAMAS) {   /* D540: acceso directo en el escritorio */
        const programa_t *p = &programas[a - INICIO_ACC_ATAJO];
        bool ok = area_atajo_crear(_(p->nome), p->caminho, p->processo, p->icone);
        klog("[GUI] inicio: acceso directo a %s en el escritorio: %s\n", p->nome, ok ? "creado" : "no se pudo (o ya estaba)");
        if (!ok) gui_aviso(_("El acceso directo ya existe o no caben más."));
    }
    else if (a >= INICIO_ACC_QUITAR && a < INICIO_ACC_QUITAR + QTD_PROGRAMAS) {   /* D540 */
        bool ok = area_atajo_quitar(programas[a - INICIO_ACC_QUITAR].caminho);
        klog("[GUI] inicio: acceso directo a %s quitado: %d\n", programas[a - INICIO_ACC_QUITAR].nome, ok);
    }
    else if (a >= INICIO_ACC_CARPETA && a < INICIO_ACC_CARPETA + QTD_PROGRAMAS) {   /* D540: la carpeta del programa */
        const programa_t *p = &programas[a - INICIO_ACC_CARPETA];
        char pasta[CAMINHO_MAX];
        txt_copia_n(pasta, p->caminho, sizeof pasta);
        char *u = NULL;
        for (char *q = pasta; *q; q++) if (*q == '/') u = q;
        if (u && u != pasta) *u = 0;
        char *argv[] = { "arquivos", pasta, NULL };
        int pid = processo_executar("/bin/arquivos", 2, argv, NULL);
        klog("[GUI] inicio -> carpeta del programa %s (pid %d)\n", pasta, pid);
    }
}

static void resposta_inicio(int indice, int janela, int dado)
{
    (void)janela; (void)dado;
    inicio_aberto = false;
    executar_acao(menu_lista_acao(&menu_inicio, indice));
}

/* Los estilos de columnas (inicio.c) avisan por aquí: elegir una acción (>= 0) o cerrarse (-1). */
static void resposta_painel(int acao)
{
    inicio_aberto = false;
    barra_sujar();
    if (acao >= 0) executar_acao(acao);
}

static bool sessao_com_troca(void) { return !permisos_sesion_raiz() && !permisos_modo_rescate(); }

/* El índice de un programa por el nombre de su proceso (-1 si no está o no está disponible). */
static int programa_por_processo(const char *proc)
{
    for (int i = 0; i < QTD_PROGRAMAS; i++)
        if (txt_compara(programas[i].processo, proc) == 0 && programa_disponivel(&programas[i])) return i;
    return -1;
}

/* Abre un menú de la barra pegado a ella: con la barra abajo, hacia arriba. */
static void abrir_menu_barra(int x, menu_lista_t *ml, menu_resposta_t resp)
{
    int y = barra_y0() + g.alt;
    if (cfg[BC_POSICION] == BC_POS_ABAJO) menu_ancorar_acima(barra_y0());
    menu_lista_abrir(x, y, ml, resp, 0, 0);
    menu_ancorar_acima(-1);
}

static void vps_cargar(void)
{
    vps_cuantas = 0;
    vps_buscar("/apps/vps", "/apps/vps");
    {   /* D340: las de la carpeta personal de la sesión */
        char vps_casa[CAMINHO_MAX];
        permisos_sessao_caminho(vps_casa, sizeof vps_casa, "/vps");
        vps_buscar(vps_casa, "/home/vps");
    }
}

/* Estilos «SaguiOS» y «Clásico»: el menú de listas con submenús de menu.c. */
static bool abrir_inicio_lista(bool classico, bool teclado)
{
    menu_lista_t *ml = &menu_inicio;
    menu_lista_iniciar(ml);
    int top[MAIS_USADOS], n = mais_usados(top);
    char t[MENU_MAX_TEXTO + 1];
    if (classico) {   /* Clásico: Programas > grupos, Frecuentes y lo de siempre, con la franja lateral */
        snformatar(t, sizeof t, ">%s", _("Programas"));
        menu_lista_linha(ml, t, MENU_NADA, NULL);
    } else {
        for (int i = 0; i < n; i++) menu_lista_linha(ml, _(programas[top[i]].nome), A_PROGRAMA + top[i], programas[top[i]].icone);
        menu_lista_linha(ml, "-", MENU_NADA, NULL);
    }
    for (int g2 = 0; g2 < QTD_GRUPOS; g2++) {
        snformatar(t, sizeof t, ">%s", _(nome_grupo[g2]));
        menu_lista_linha(ml, t, MENU_NADA, NULL);
        if (g2 == G_JUEGOS) {   /* D672: un submenú por categoría, solo las que tienen algún juego */
            for (int c = 0; c < QTD_CAT_JUEGOS; c++) {
                bool alguno = false;
                for (int i = 0; i < QTD_PROGRAMAS && !alguno; i++)
                    alguno = programas[i].grupo == g2 && categoria_juego(&programas[i]) == c && programa_disponivel(&programas[i]);
                if (!alguno) continue;
                snformatar(t, sizeof t, ">%s", _(nome_cat_juego[c]));
                menu_lista_linha(ml, t, MENU_NADA, NULL);
                for (int i = 0; i < QTD_PROGRAMAS; i++)
                    if (programas[i].grupo == g2 && categoria_juego(&programas[i]) == c && programa_disponivel(&programas[i]))
                        menu_lista_linha(ml, _(programas[i].nome), A_PROGRAMA + i, programas[i].icone);
                menu_lista_linha(ml, "<", MENU_NADA, NULL);
            }
        } else {
            for (int i = 0; i < QTD_PROGRAMAS; i++)
                if (programas[i].grupo == g2 && programa_disponivel(&programas[i])) menu_lista_linha(ml, _(programas[i].nome), A_PROGRAMA + i, programas[i].icone);
        }
        menu_lista_linha(ml, "<", MENU_NADA, NULL);
    }
    vps_cargar();
    if (vps_cuantas) {
        snformatar(t, sizeof t, ">%s", _("Mis aplicaciones"));
        menu_lista_linha(ml, t, MENU_NADA, NULL);
        for (int i = 0; i < vps_cuantas; i++) menu_lista_linha(ml, vps_nombre[i], A_VPS + i, &arte_mini_vps);
        menu_lista_linha(ml, "<", MENU_NADA, NULL);
    }
    if (classico) {
        menu_lista_linha(ml, "<", MENU_NADA, NULL);   /* cierra «Programas» */
        snformatar(t, sizeof t, ">%s", _("Frecuentes"));
        menu_lista_linha(ml, t, MENU_NADA, NULL);
        for (int i = 0; i < n; i++) menu_lista_linha(ml, _(programas[top[i]].nome), A_PROGRAMA + top[i], programas[top[i]].icone);
        menu_lista_linha(ml, "<", MENU_NADA, NULL);
        int ia = programa_por_processo("arquivos"), ic = programa_por_processo("configuracion");
        if (ia >= 0) menu_lista_linha(ml, _(programas[ia].nome), A_PROGRAMA + ia, programas[ia].icone);
        if (ic >= 0) menu_lista_linha(ml, _(programas[ic].nome), A_PROGRAMA + ic, programas[ic].icone);
    }
    menu_lista_linha(ml, "-", MENU_NADA, NULL);
    menu_lista_linha(ml, _("Ejecutar..."), A_EJECUTAR, &arte_inicio);
    menu_lista_linha(ml, _("Configuración de pantalla"), A_PANTALLA, &arte_mini_pantalla);
    snformatar(t, sizeof t, _("Acerca de %s"), SAGUI_NOME);
    menu_lista_linha(ml, t, A_ACERCA, &arte_icone_sobre);
    menu_lista_linha(ml, "-", MENU_NADA, NULL);
    /* D113: "Apagar..." siempre se puede elegir. Sin ACPI utilizable, el
     * apagado graba los discos y avisa de que ya se puede apagar con el botón. */
    menu_lista_linha(ml, _("Apagar..."), A_APAGAR, NULL);
    menu_lista_linha(ml, _("Reiniciar..."), A_REINICIAR, NULL);
    /* D340: sin la sesión de pruebas ni el modo rescate (no hay pantalla de inicio de sesión a la que volver). */
    if (sessao_com_troca()) {
        menu_lista_linha(ml, _("Bloquear"), A_BLOQUEAR, NULL);   /* D371 */
        menu_lista_linha(ml, _("Cerrar sesión..."), A_SAIR, NULL);
        menu_lista_linha(ml, _("Cambiar de usuario..."), A_TROCAR, NULL);
    }
    if (classico) menu_decorar(SAGUI_NOME, 1);
    int y = barra_y0() + g.alt;
    if (cfg[BC_POSICION] == BC_POS_ABAJO) menu_ancorar_acima(barra_y0());
    bool ok = menu_lista_abrir(INICIO_X, y, ml, resposta_inicio, 0, 0);
    menu_ancorar_acima(-1);
    menu_decorar(NULL, 0);
    (void)teclado;
    return ok;
}

/* Estilos «Dos columnas» y «Moderno»: el panel de inicio.c con los datos del menú. */
static inicio_item_t pitens[INICIO_MAX];
static int npitens;

static void pitem(const char *texto, int acao, const desenho_t *ic, int grupo)
{
    if (npitens >= INICIO_MAX) return;
    inicio_item_t *q = &pitens[npitens++];
    txt_copia_n(q->texto, texto, sizeof q->texto);
    q->acao = acao;
    q->icone = ic;
    q->grupo = grupo;
    q->icono = 0;
    q->proc[0] = 0; q->claves[0] = 0; q->ruta[0] = 0;
}

/* D540: la ruta real de una ruta que ve el programa (/home es la carpeta de la sesión, D340). */
static void ruta_real(const char *v, char *d, size_t n)
{
    if (txt_comeca_com(v, "/home") && (v[5] == 0 || v[5] == '/')) permisos_sessao_caminho(d, n, v + 5);
    else txt_copia_n(d, v, n);
}

/* ¿Existe la carpeta? También dentro de un volumen montado (se mira en el listado de la de arriba). */
static bool pasta_existe(const char *real)
{
    char pai[CAMINHO_MAX];
    txt_copia_n(pai, real, sizeof pai);
    char *u = NULL;
    for (char *q = pai; *q; q++) if (*q == '/') u = q;
    if (!u) return false;
    const char *nome = u + 1;
    if (u == pai) { pai[1] = 0; } else *u = 0;
    entrada_pasta_t e;
    for (int i = 0; i < 400 && vps_listar(pai, i, &e); i++)
        if (e.tipo == TIPO_PASTA && txt_compara(e.nome, nome) == 0) return true;
    return false;
}

/* D540: las carpetas de la persona (Documentos, Imágenes...), creadas en su carpeta personal la primera vez si no existen. */
static void carpetas_pessoais(void)
{
    static const struct { const char *dir; const char *nombre; const desenho_t *ic; } c[] = {
        { "Documentos", N_("Documentos"), &arte_icone_editor }, { "Imagenes", N_("Imágenes"), &arte_icone_visor },
        { "Descargas", N_("Descargas"), &arte_icone_arquivos }, { "Musica", N_("Música"), &arte_mini_musica },
        { "Videos", N_("Vídeos"), &arte_mini_video },
    };
    for (int k = 0; k < 5; k++) {
        char real[CAMINHO_MAX], vista[CAMINHO_MAX];
        snformatar(vista, sizeof vista, "/home/%s", c[k].dir);
        ruta_real(vista, real, sizeof real);
        if (!pasta_existe(real)) {
            const char *rel;
            montagem_t *mt = montagem_de(real, &rel);   /* /home suele ser un disco montado: el VFS en RAM no lo ve */
            int r = mt ? mt->fs->criar_pasta(mt->priv, rel) : vfs_criar(real, TIPO_PASTA, NULL);
            if (r < 0 || !pasta_existe(real)) continue;
            if (permisos_sessao_casa()[0] || mt) vfs_fixar_meta(real, (int32_t)permisos_uid_inicial(), (int32_t)permisos_sessao_gid(), -1);
            klog("[GUI] inicio: carpeta creada %s\n", real);
        }
        txt_copia_n(carpeta_ruta[k], vista, CAMINHO_MAX);
        pitem(_(c[k].nombre), A_CARPETA + k, c[k].ic, IG_LUGAR);
    }
}

/* D540: las unidades de red de la cuenta (D485): una línea por unidad, el nombre es el primer campo. */
static void carpetas_red(int k0)
{
    char real[CAMINHO_MAX];
    permisos_sessao_caminho(real, sizeof real, "/.config/unidades-red");
    uint8_t *d = NULL;
    uint32_t tam = 0;
    if (vfs_ler_inteiro(real, &d, &tam) < 0 || !d) return;
    const char *p = (const char *)d, *fim = p + tam;
    int k = k0;
    while (p < fim && k < k0 + 3 && k < CARPETAS_MAX) {
        const char *l = p, *e = p;
        while (e < fim && *e != '\n') e++;
        p = e < fim ? e + 1 : e;
        const char *tab = l;
        while (tab < e && *tab != '\t') tab++;
        if (l >= e || *l == '#' || tab - l <= 0 || tab - l > 24) continue;
        char nome[28];
        txt_copia_n(nome, l, (size_t)(tab - l) + 1); nome[tab - l] = 0;
        char t[48];
        snformatar(carpeta_ruta[k], CAMINHO_MAX, "/red/%s", nome);
        snformatar(t, sizeof t, "%s", nome);
        pitem(t, A_CARPETA + k, &arte_mini_pantalla, IG_LUGAR);
        k++;
    }
    kfree(d);
}

/* D540: los documentos recientes que las aplicaciones anotan en ~/.config/recientes (libsagui, diálogo de abrir y guardar). */
static void documentos_recientes(void)
{
    idatos_recargar_recientes();
    const char *rutas[DOCS_MAX];
    int n = idatos_recientes(NULL, DOCS_MAX, rutas), k = 0;
    for (int i = 0; i < n && k < DOCS_MAX; i++) {
        char real[CAMINHO_MAX];
        ruta_real(rutas[i], real, sizeof real);
        if (!vfs_existe_arquivo(real)) continue;
        const char *app = idatos_app_de_reciente(rutas[i]);
        int pi = -1;
        for (int q = 0; q < QTD_PROGRAMAS && pi < 0; q++)
            if (txt_compara(nome_programa(programas[q].caminho), app) == 0 && programa_disponivel(&programas[q])) pi = q;
        if (pi < 0) continue;
        txt_copia_n(doc_ruta[k], rutas[i], IDATOS_RUTA);
        doc_prog[k] = pi;
        const char *base = rutas[i], *q2 = rutas[i];
        for (; *q2; q2++) if (*q2 == '/') base = q2 + 1;
        pitem(base, A_DOC + k, programas[pi].icone, IG_DOC);
        txt_copia_n(pitens[npitens - 1].proc, programas[pi].processo, IDATOS_CLAVE);
        k++;
    }
}

static bool abrir_inicio_painel(int estilo, bool teclado)
{
    npitens = 0;
    idatos_cargar();
    int top[10], n = mais_usados_n(top, 10);
    for (int i = 0; i < n; i++) { pitem(_(programas[top[i]].nome), A_PROGRAMA + top[i], programas[top[i]].icone, IG_FREQ); txt_copia_n(pitens[npitens - 1].proc, programas[top[i]].processo, IDATOS_CLAVE); }
    for (int g2 = 0; g2 < QTD_GRUPOS; g2++)
        for (int c = 0; c < (g2 == G_JUEGOS ? QTD_CAT_JUEGOS : 1); c++)   /* D672: los juegos, ordenados por categoría */
        for (int i = 0; i < QTD_PROGRAMAS; i++)
            if (programas[i].grupo == g2 && (g2 != G_JUEGOS || categoria_juego(&programas[i]) == c) && programa_disponivel(&programas[i])) {
                pitem(_(programas[i].nome), A_PROGRAMA + i, programas[i].icone, g2);
                txt_copia_n(pitens[npitens - 1].proc, programas[i].processo, IDATOS_CLAVE);
            }
    vps_cargar();
    for (int i = 0; i < vps_cuantas; i++) pitem(vps_nombre[i], A_VPS + i, &arte_mini_vps, QTD_GRUPOS);
    int ia = programa_por_processo("arquivos"), ic = programa_por_processo("configuracion"), it = programa_por_processo("tareas"), iy = programa_por_processo("ayuda-gui");
    /* la columna de la derecha */
    if (ia >= 0) pitem(_(programas[ia].nome), A_PROGRAMA + ia, programas[ia].icone, IG_LUGAR);
    carpetas_pessoais();
    carpetas_red(5);
    pitem(_("Impresoras"), A_AJUSTE + ajuste_indice("impresoras"), &arte_icone_configuracion, IG_LUGAR);   /* la página de Configuración, aunque esté vacía */
    if (ic >= 0) pitem(_(programas[ic].nome), A_PROGRAMA + ic, programas[ic].icone, IG_LUGAR);
    if (iy >= 0) pitem(_(programas[iy].nome), A_PROGRAMA + iy, programas[iy].icone, IG_LUGAR);
    if (it >= 0) pitem(_(programas[it].nome), A_PROGRAMA + it, programas[it].icone, IG_LUGAR);
    pitem(_("Ejecutar..."), A_EJECUTAR, &arte_inicio, IG_LUGAR);
    pitem(_("Acerca de"), A_ACERCA, &arte_icone_sobre, IG_LUGAR);   /* sin el nombre ni la versión: ya está en la ventana */
    /* el botón de la cuenta */
    pitem(_("Cuentas de usuario..."), A_USUARIOS, NULL, IG_CUENTA);
    if (sessao_com_troca()) {
        pitem(_("Cambiar de usuario..."), A_TROCAR, NULL, IG_CUENTA);
        pitem(_("Bloquear"), A_BLOQUEAR, NULL, IG_CUENTA);   /* D371 */
        pitem(_("Cerrar sesión..."), A_SAIR, NULL, IG_CUENTA);
    }
    /* el botón de apagado (sin «Suspender»: SaguiOS todavía no suspende) */
    pitem(_("Apagar..."), A_APAGAR, NULL, IG_ENERGIA);
    pitem(_("Reiniciar..."), A_REINICIAR, NULL, IG_ENERGIA);
    /* solo para el buscador: páginas de Configuración, acciones y documentos recientes */
    for (int i = 0; i < AJUSTES_MAX; i++) {
        pitem(_(ajustes[i].nombre), A_AJUSTE + i, &arte_icone_configuracion, IG_AJUSTE);
        txt_copia_n(pitens[npitens - 1].claves, _(ajustes[i].claves), sizeof pitens[0].claves);
    }
    {
        static const struct { const char *t; int a; const char *claves; } ac[] = {
            { N_("Apagar el equipo"), A_APAGAR, N_("apagar apagado shutdown power off") },
            { N_("Reiniciar el equipo"), A_REINICIAR, N_("reiniciar reinicio restart reboot") },
            { N_("Bloquear la pantalla"), A_BLOQUEAR, N_("bloquear lock sesion") },
            { N_("Cerrar sesión"), A_SAIR, N_("cerrar sesion logout salir") },
            { N_("Cambiar de usuario"), A_TROCAR, N_("usuario cuenta switch") },
            { N_("Hacer una captura de pantalla"), A_CAPTURA, N_("captura pantallazo screenshot imprimir pantalla") },
            { N_("Ejecutar un programa"), A_EJECUTAR, N_("ejecutar run comando orden") },
        };
        for (int i = 0; i < 7; i++) {
            if (!sessao_com_troca() && (ac[i].a == A_SAIR || ac[i].a == A_TROCAR || ac[i].a == A_BLOQUEAR)) continue;
            pitem(_(ac[i].t), ac[i].a, &arte_inicio, IG_ACCION);
            txt_copia_n(pitens[npitens - 1].claves, _(ac[i].claves), sizeof pitens[0].claves);
        }
    }
    if (cfg[BC_RECIENTES]) documentos_recientes();
    inicio_pedido_t pd = { .itens = pitens, .n = npitens, .ngrupos = QTD_GRUPOS, .usuario = sessao_utilizador(),
                           .acao = resposta_painel, .x = INICIO_X, .y_barra = barra_y0(), .alt_barra = g.alt,
                           .acima = cfg[BC_POSICION] == BC_POS_ABAJO, .buscador_abajo = cfg[BC_BUSCADOR] != 0,
                           .translucido = cfg[BC_TRANSLUCIDO] != 0, .teclado = teclado, .estilo = estilo,
                           .nusados = cfg[BC_NUSADOS], .iconos_grandes = cfg[BC_ICONOS_MENU] != 0, .animar = cfg[BC_ANIM_INICIO] != 0,
                           .todos_alfa = cfg[BC_TODOS_VISTA] != 0, .recientes = cfg[BC_RECIENTES] != 0 };
    for (int i = 0; i < QTD_GRUPOS; i++) txt_copia_n(pd.grupos[i], _(nome_grupo[i]), sizeof pd.grupos[i]);
    txt_copia_n(pd.grupos[QTD_GRUPOS], _("Mis aplicaciones"), sizeof pd.grupos[0]);
    pd.ngrupos = QTD_GRUPOS + 1;
    return inicio_painel_abrir(&pd);
}

void barra_abrir_inicio(bool teclado)
{
    if (inicio_aberto) { menu_cancelar(); return; }   /* el mismo botón (o tecla) cierra */
    int est = cfg[BC_MENU];
    bool ok = est >= BC_MENU_DOS_COL ? abrir_inicio_painel(est, teclado) : abrir_inicio_lista(est == BC_MENU_CLASICO, teclado);
    if (!ok) return;
    inicio_aberto = true;
    barra_sujar();
    klog("[GUI] menu Inicio aberto (%s, estilo %d)\n", teclado ? "teclado" : "mouse", est);
    if (teclado && est < BC_MENU_DOS_COL) menu_destacar_primeira();
}

/* ------------------------------------------------------------ clics */

static menu_lista_t menu_extra;

static void resposta_extra(int indice, int janela, int dado)
{
    (void)janela; (void)dado;
    int a = menu_lista_acao(&menu_extra, indice);
    if (a >= A_JANELA) gui_janela_ativar(a - A_JANELA);
    else if (a == A_TAREFAS) gui_abrir_tarefas();
    else if (a == A_FECHA) {   /* D080: la ventana "Fecha y hora" */
        char *argv[] = { "zona", "--ventana", NULL };
        gui_abrir_unico("zona", "/bin/zona", 2, argv);
    }
}

/* "»": las ventanas que no cupieron en la barra. */
static void menu_ocultas(void)
{
    menu_lista_t *ml = &menu_extra;
    menu_lista_iniciar(ml);
    for (int i = 0; i < lay.nocultas; i++) {
        janela_barra_t *j = &jb[lay.ocultas[i]];
        char t[MENU_MAX_TEXTO + 1];
        snformatar(t, sizeof t, "%s%s", j->foco ? "*" : "", j->titulo);
        menu_lista_linha(ml, t, A_JANELA + j->id, icone_do_processo(j->processo));
    }
    abrir_menu_barra(lay.mais_x, ml, resposta_extra);
}

static void mostrar_data(void)
{
    static const char *const dias[] = { N_("domingo"), N_("lunes"), N_("martes"), N_("miércoles"), N_("jueves"), N_("viernes"), N_("sábado") };
    static const char *const meses[] = { N_("enero"), N_("febrero"), N_("marzo"), N_("abril"), N_("mayo"), N_("junio"), N_("julio"),
                                         N_("agosto"), N_("septiembre"), N_("octubre"), N_("noviembre"), N_("diciembre") };
    fuso_data_t d;
    hora_local(&d);
    char t[96], h[16];
    texto_hora(h, sizeof h, &d);
    const char *dia_s = _(dias[d.dia_semana % 7]), *mes_s = _(meses[(d.mes >= 1 && d.mes <= 12) ? d.mes - 1 : 0]);
    if (idioma_fecha_mdy()) snformatar(t, sizeof t, "%s, %s %u, %u, %s %s", dia_s, mes_s, d.dia, d.ano, h, d.abrev);   /* D313 */
    else snformatar(t, sizeof t, _("%s, %u de %s de %u, %s %s"), dia_s, d.dia, mes_s, d.ano, h, d.abrev);
    gui_aviso(t);
}

/* El menú de las ventanas de un grupo (con «agrupar»). */
static void menu_grupo(const char *processo, int x)
{
    menu_lista_t *ml = &menu_extra;
    menu_lista_iniciar(ml);
    for (int i = 0; i < njb; i++) {
        if (txt_compara(jb[i].processo, processo) != 0) continue;
        char t[MENU_MAX_TEXTO + 1];
        snformatar(t, sizeof t, "%s%s", jb[i].foco ? "*" : "", jb[i].titulo);
        menu_lista_linha(ml, t, A_JANELA + jb[i].id, icone_do_processo(jb[i].processo));
    }
    abrir_menu_barra(x, ml, resposta_extra);
}

bool barra_tratar_clique(int x, int y, unsigned botoes)
{
    y -= barra_y0();   /* a partir de aquí, coordenadas de la barra */
    calcular();
    bool esq = (botoes & BOTAO_ESQUERDO) != 0, dir = (botoes & BOTAO_DIREITO) != 0;
    if (x >= INICIO_X && x < INICIO_X + INICIO_L) { barra_abrir_inicio(false); return true; }
    for (int i = 0; i < lay.nbt; i++) {
        botao_t *b = &lay.bt[i];
        if (x < b->x || x >= b->x + b->l) continue;
        janela_barra_t *j = &jb[b->j];
        if (b->n > 1) { if (esq || dir) menu_grupo(j->processo, x); return true; }   /* D361: un grupo abre la lista de sus ventanas */
        if (dir) {
            if (cfg[BC_POSICION] == BC_POS_ABAJO) menu_ancorar_acima(barra_y0());
            gui_janela_menu(j->id, x, barra_y0() + g.alt);
            menu_ancorar_acima(-1);
            return true;
        }
        if (!esq) return true;
        /* Como en Windows: con el foco, el botón minimiza; sin él, trae hacia arriba. */
        klog("[GUI] barra: clique na tarefa %d (%s)\n", j->id, j->foco ? "minimizar" : "ativar");
        if (j->foco) gui_janela_minimizar(j->id);
        else gui_janela_ativar(j->id);
        return true;
    }
    if (lay.mais_x >= 0 && x >= lay.mais_x && x < lay.mais_x + MAIS_L) { menu_ocultas(); return true; }
    int ic = icone_em(x, y + barra_y0());
    if (ic >= 0) { if (esq) bandeja_clicar(ic); return true; }
    if (cfg[BC_RELOJ] && x >= lay.relogio_x - 6) {
        if (esq) mostrar_data();
        else if (dir) {   /* D080: botón derecho en el reloj */
            menu_lista_iniciar(&menu_extra);
            menu_lista_linha(&menu_extra, _("Ajustar fecha y hora..."), A_FECHA, NULL);
            abrir_menu_barra(x - 150 > 0 ? x - 150 : 0, &menu_extra, resposta_extra);
            klog("[GUI] relogio: menu de contexto\n");
        }
        return true;
    }
    if (dir) {   /* la barra vacía: el atajo del Administrador de tareas */
        menu_lista_iniciar(&menu_extra);
        menu_lista_linha(&menu_extra, _("Administrador de tareas\tCtrl+Mayús+Esc"), A_TAREFAS, &arte_icone_tarefas);
        abrir_menu_barra(x, &menu_extra, resposta_extra);
    }
    return true;
}

/* ------------------------------------------------------------ ajustes por la llamada de sistema (D361) */

void barra_conf_padrao(void)
{
    memcpy(cfg, cfg_padrao, sizeof cfg);
    g_recalcular();
    g.visivel = true;
}

int32_t barra_info(uint32_t ptr, uint32_t n)
{
    info_barra_t i;
    memset(&i, 0, sizeof i);
    i.versao = 1;
    memcpy(i.v, cfg, sizeof cfg);
    i.visivel = barra_esta_visivel();
    i.x = 0; i.y = barra_y0(); i.l = largura_barra(); i.a = g.alt;
    i.menu_aberto = inicio_aberto;
    if (inicio_aberto) inicio_painel_retangulo(&i.menu_x, &i.menu_y, &i.menu_l, &i.menu_a);
    if (n > sizeof i) n = sizeof i;
    if (!usuario_ok((void *)ptr, n, true)) return ERRO_ENDERECO;
    memcpy((void *)ptr, &i, n);
    return 0;
}

int32_t barra_gravar(uint32_t ptr, uint32_t n)
{
    info_barra_t i;
    if (n < sizeof i || !usuario_ok((void *)ptr, sizeof i, false)) return ERRO_ENDERECO;
    memcpy(&i, (void *)ptr, sizeof i);
    if (i.versao != 1) return ERRO_INVALIDO;
    uint8_t novo[BC_N];
    for (int k = 0; k < BC_N; k++) novo[k] = i.v[k] > cfg_max[k] ? cfg_max[k] : i.v[k];
    if (novo[BC_ALTURA] < 20) novo[BC_ALTURA] = 20;
    if (memcmp(novo, cfg, sizeof cfg) == 0) return 0;
    bool geom = novo[BC_POSICION] != cfg[BC_POSICION] || novo[BC_ALTURA] != cfg[BC_ALTURA] ||
                novo[BC_AUTOOCULTAR] != cfg[BC_AUTOOCULTAR] || novo[BC_ICONOS] != cfg[BC_ICONOS];
    if (menu_aberto()) menu_cancelar();   /* un menú abierto se colocó para la barra de antes */
    if (gui_ativa()) barra_sujar();       /* el sitio viejo */
    memcpy(cfg, novo, sizeof cfg);
    g_recalcular();
    g.visivel = true;
    g.fora_desde = relogio_tiques();
    klog("[GUI] barra: posicion %d altura %d autoocultar %d menu %d tema %d\n", cfg[BC_POSICION], g.alt, cfg[BC_AUTOOCULTAR],
         cfg[BC_MENU], cfg[BC_TEMA]);
    if (gui_ativa()) {
        if (geom) janelas_area_mudou();   /* ventanas maximizadas y colocación; también redibuja todo */
        else barra_sujar();
        gui_mostrar();
    }
    return 0;
}
