// SPDX-License-Identifier: GPL-3.0-only
/* i2c_hid_logica.h - la parte pura de HID sobre I2C (D514): el descriptor HID de 30 bytes, las
 * órdenes (reinicio, encendido, GET/SET_REPORT), sacar del descriptor de informe un panel de
 * precisión («Precision Touchpad», PTP: dedos con punta, confianza, identificador y posición) o un
 * ratón (el modo «mouse» con el que arrancan casi todos los paneles), y decodificar sus informes en
 * cuadros para los gestos de painel_logica.h (los mismos de los paneles PS/2, D407).
 *
 * Sin hardware: lo usa kernel/dispositivos/i2c_hid.c y lo prueban en el PC tests/i2c_hid_unidad.c
 * (h514) con descriptores e informes construidos a mano.
 *
 * Fuentes (solo hechos; el código es propio): «HID over I2C Protocol Specification» 1.0 de Microsoft
 * (descriptor, registros, órdenes y su formato), «Windows Precision Touchpad Required HID Top-Level
 * Collections» (usos del panel de precisión, modo de entrada = 3, informe selectivo), «HID Usage
 * Tables» (página 0x0D Digitizers) y, para contrastar, ihidev(4)/imt(4) de OpenBSD (ISC). */
#ifndef SAGUI_I2C_HID_LOGICA_H
#define SAGUI_I2C_HID_LOGICA_H
#include "hid_informe.h"
#include "painel_logica.h"

/* ------------------------------------------------------------ descriptor HID */

typedef struct {
    uint16_t tam, versao, tam_rel, reg_rel, reg_ent, max_ent, reg_sai, max_sai, reg_cmd, reg_dados;
    uint16_t vid, pid, ver;
} ihid_desc_t;

static inline uint16_t ihid_le16(const uint8_t *b) { return (uint16_t)(b[0] | b[1] << 8); }

/* Los 30 bytes que da el dispositivo en el registro del descriptor (el de _DSM). Devuelve un texto
 * con lo que no encaja (para el registro) o NULL si es válido. */
static inline const char *ihid_desc_ler(const uint8_t *b, int n, ihid_desc_t *d)
{
    if (n < 30) return "descriptor corto";
    d->tam = ihid_le16(b);      d->versao = ihid_le16(b + 2);
    d->tam_rel = ihid_le16(b + 4); d->reg_rel = ihid_le16(b + 6);
    d->reg_ent = ihid_le16(b + 8); d->max_ent = ihid_le16(b + 10);
    d->reg_sai = ihid_le16(b + 12); d->max_sai = ihid_le16(b + 14);
    d->reg_cmd = ihid_le16(b + 16); d->reg_dados = ihid_le16(b + 18);
    d->vid = ihid_le16(b + 20); d->pid = ihid_le16(b + 22); d->ver = ihid_le16(b + 24);
    if (d->tam != 30) return "wHIDDescLength no es 30";
    if (d->versao != 0x0100) return "bcdVersion no es 1.00";
    if (d->tam_rel < 10 || d->tam_rel > 4096) return "descriptor de informe de tamano absurdo";
    if (d->max_ent < 4 || d->max_ent > 1024) return "wMaxInputLength absurdo";
    if (!d->reg_rel || !d->reg_ent || !d->reg_cmd || !d->reg_dados) return "registro 0";
    return 0;
}

/* ------------------------------------------------------------ órdenes */

#define IHID_OP_RESET      0x01
#define IHID_OP_GET_REPORT 0x02
#define IHID_OP_SET_REPORT 0x03
#define IHID_OP_SET_POWER  0x08
#define IHID_TIPO_ENTRADA  1
#define IHID_TIPO_SAIDA    2
#define IHID_TIPO_CARACT   3

/* Registro de órdenes + los dos bytes de la orden (+ el identificador si es >= 15). */
static inline int ihid_cmd_base(uint8_t *b, const ihid_desc_t *d, int op, int tipo, uint8_t id, int arg)
{
    int n = 0;
    b[n++] = (uint8_t)d->reg_cmd; b[n++] = (uint8_t)(d->reg_cmd >> 8);
    if (op == IHID_OP_SET_POWER) b[n++] = (uint8_t)(arg & 3);
    else b[n++] = (uint8_t)(tipo << 4 | (id >= 15 ? 15 : id));
    b[n++] = (uint8_t)op;
    if (op != IHID_OP_SET_POWER && op != IHID_OP_RESET && id >= 15) b[n++] = id;
    return n;
}

static inline int ihid_cmd_reset(uint8_t b[4], const ihid_desc_t *d) { return ihid_cmd_base(b, d, IHID_OP_RESET, 0, 0, 0); }
/* ligar: estado ON (0); si no, SLEEP (1). */
static inline int ihid_cmd_energia(uint8_t b[4], const ihid_desc_t *d, bool ligar)
{
    return ihid_cmd_base(b, d, IHID_OP_SET_POWER, 0, 0, ligar ? 0 : 1);
}

/* GET_REPORT: orden + registro de datos; después se leen 2 bytes de tamaño + el informe. */
static inline int ihid_cmd_get_report(uint8_t b[8], const ihid_desc_t *d, int tipo, uint8_t id)
{
    int n = ihid_cmd_base(b, d, IHID_OP_GET_REPORT, tipo, id, 0);
    b[n++] = (uint8_t)d->reg_dados; b[n++] = (uint8_t)(d->reg_dados >> 8);
    return n;
}

/* SET_REPORT: orden + registro de datos + tamaño (2 + id? + datos) + id (si no es 0) + datos (sin el
 * identificador). Devuelve los bytes, o -1 si no caben en max. */
static inline int ihid_cmd_set_report(uint8_t *b, int max, const ihid_desc_t *d, int tipo, uint8_t id,
                                      const uint8_t *dados, int nd)
{
    if (max < 12 + nd) return -1;
    int n = ihid_cmd_base(b, d, IHID_OP_SET_REPORT, tipo, id, 0);
    b[n++] = (uint8_t)d->reg_dados; b[n++] = (uint8_t)(d->reg_dados >> 8);
    int tam = 2 + (id ? 1 : 0) + nd;
    b[n++] = (uint8_t)tam; b[n++] = (uint8_t)(tam >> 8);
    if (id) b[n++] = id;
    for (int i = 0; i < nd; i++) b[n++] = dados[i];
    return n;
}

/* ------------------------------------------------------------ usos */

#define IHID_USO_PAINEL       0x000D0005u   /* Touch Pad (colección de aplicación del PTP) */
#define IHID_USO_CONFIG       0x000D000Eu   /* Device Configuration */
#define IHID_USO_DEDO         0x000D0022u   /* Finger (colección lógica de cada contacto) */
#define IHID_USO_PONTA        0x000D0042u   /* Tip Switch */
#define IHID_USO_CONFIANCA    0x000D0047u   /* Confidence */
#define IHID_USO_MODO_ENT     0x000D0052u   /* Input Mode (3 = panel de precisión) */
#define IHID_USO_ID_CONTATO   0x000D0051u   /* Contact Identifier */
#define IHID_USO_CONTAGEM     0x000D0054u   /* Contact Count */
#define IHID_USO_CONTAGEM_MAX 0x000D0055u   /* Contact Count Maximum */
#define IHID_USO_TEMPO        0x000D0056u   /* Scan Time */
#define IHID_USO_SUPERFICIE   0x000D0057u   /* Surface Switch */
#define IHID_USO_BOTAO_SW     0x000D0058u   /* Button Switch */
#define IHID_USO_TIPO_BOTAO   0x000D0059u   /* Pad Type (0 = clickpad) */
#define IHID_USO_PAN_H        0x000C0238u   /* AC Pan (rueda horizontal) */
#define IHID_MODO_PTP         3

/* ------------------------------------------------------------ el modelo */

typedef struct { bool ok; uint16_t bit; uint8_t tam, sinal; int32_t lmin, lmax, pmin, pmax; int8_t exp; uint32_t un; } ihid_f_t;

static inline void ihid_f_de(ihid_f_t *f, const hid_campo_t *c)
{
    f->ok = true; f->bit = c->bit; f->tam = c->tam; f->sinal = c->sinal;
    f->lmin = c->lmin; f->lmax = c->lmax; f->pmin = c->pmin; f->pmax = c->pmax;
    f->exp = c->expoente; f->un = c->unidade;
}

/* El informe (sin el byte del identificador) y un campo -> valor. */
static inline int32_t ihid_f_ler(const ihid_f_t *f, const uint8_t *r, int n)
{
    return f->ok ? hid_ler_bits(r, n, f->bit, f->tam, f->sinal) : 0;
}

#define IHID_DEDOS_MAX 5
typedef struct {
    bool     ok;
    uint8_t  id;                     /* identificador del informe de entrada */
    int      n_dedos;                /* contactos por informe */
    ihid_f_t ponta[IHID_DEDOS_MAX], confianca[IHID_DEDOS_MAX], ident[IHID_DEDOS_MAX];
    ihid_f_t x[IHID_DEDOS_MAX], y[IHID_DEDOS_MAX];
    ihid_f_t contagem, tempo, botao[3];
    /* Feature: modo de entrada y, quizá, informe selectivo (superficie y botón) */
    uint8_t  id_modo; ihid_f_t modo; int tam_modo;
    uint8_t  id_sel;  ihid_f_t sup, bot; int tam_sel;
    uint8_t  id_max;                 /* Contact Count Maximum (solo para el registro) */
    /* el rango, en «unidades del panel» de painel_logica.h (y escalada para que sea cuadrada) */
    int32_t  xlmin, xlmax, ylmin, ylmax;
    int32_t  fator_y;                /* x256: y_cruda * fator_y / 256 = misma unidad que la x */
    int32_t  larg_mm10, alt_mm10;    /* tamaño físico en décimas de mm (0 = no se sabe) */
} ihid_ptp_t;

typedef struct {
    bool     ok;
    uint8_t  id;
    ihid_f_t x, y, roda, pan;
    ihid_f_t botao[5];
    int      n_botoes;
} ihid_rato_t;

/* Tamaño físico de un campo en décimas de milímetro (unidad cm o pulgadas con su exponente). */
static inline int32_t ihid_fisico_mm10(const ihid_f_t *f)
{
    int32_t d = f->pmax - f->pmin;
    if (d <= 0) return 0;
    uint32_t sist = f->un & 0xF, cm = (f->un >> 4) & 0xF;
    if (cm != 1) return 0;   /* la longitud a la primera potencia */
    /* en décimas de mm: cm -> x100; pulgadas -> x254 */
    int32_t v = d * (sist == 1 ? 100 : sist == 3 ? 254 : 0);
    if (!v) return 0;
    int e = f->exp;
    while (e > 0 && v < 100000000) { v *= 10; e--; }
    while (e < 0) { v /= 10; e++; }
    return v;
}

/* Saca el panel de precisión (si lo hay) y el ratón (si lo hay) de los campos (hid_analisar_tudo). */
static inline void ihid_extrair(const hid_desc_t *d, ihid_ptp_t *p, ihid_rato_t *m)
{
    ihid_ptp_t zp = { 0 };
    ihid_rato_t zm = { 0 };
    *p = zp; *m = zm;
    uint16_t col_dedo[IHID_DEDOS_MAX];
    int nd = 0;
    bool tem_id_ptp = false;
    for (int i = 0; i < d->n; i++) {
        const hid_campo_t *c = &d->c[i];
        if (c->caract) {
            if (c->uso == IHID_USO_MODO_ENT && !p->modo.ok) { ihid_f_de(&p->modo, c); p->id_modo = c->id; }
            else if (c->uso == IHID_USO_SUPERFICIE && !p->sup.ok) { ihid_f_de(&p->sup, c); p->id_sel = c->id; }
            else if (c->uso == IHID_USO_BOTAO_SW && !p->bot.ok) { ihid_f_de(&p->bot, c); p->id_sel = c->id; }
            else if (c->uso == IHID_USO_CONTAGEM_MAX && !p->id_max) p->id_max = c->id ? c->id : 0xFF;
            continue;
        }
        if (c->aplicacao == IHID_USO_PAINEL) {
            if (!tem_id_ptp) { p->id = c->id; tem_id_ptp = true; }
            if (c->id != p->id) continue;
            if (c->uso_colecao == IHID_USO_DEDO) {
                int k;
                for (k = 0; k < nd; k++) if (col_dedo[k] == c->colecao) break;
                if (k == nd) {
                    if (nd >= IHID_DEDOS_MAX) continue;
                    col_dedo[nd++] = c->colecao;
                }
                if (c->uso == IHID_USO_PONTA) ihid_f_de(&p->ponta[k], c);
                else if (c->uso == IHID_USO_CONFIANCA) ihid_f_de(&p->confianca[k], c);
                else if (c->uso == IHID_USO_ID_CONTATO) ihid_f_de(&p->ident[k], c);
                else if (c->uso == HID_USO_X && !c->relativo) ihid_f_de(&p->x[k], c);
                else if (c->uso == HID_USO_Y && !c->relativo) ihid_f_de(&p->y[k], c);
            } else if (c->uso == IHID_USO_CONTAGEM) ihid_f_de(&p->contagem, c);
            else if (c->uso == IHID_USO_TEMPO) ihid_f_de(&p->tempo, c);
            else if ((c->uso >> 16) == HID_PAGINA_BOTAO && !c->matriz) {
                uint32_t b = c->uso & 0xFFFF;
                if (b >= 1 && b <= 3) ihid_f_de(&p->botao[b - 1], c);
            }
        } else if (c->aplicacao == HID_USO_RATO || c->aplicacao == HID_USO_PONTEIRO) {
            if (!m->ok) { m->ok = true; m->id = c->id; }
            if (c->id != m->id) continue;
            if (c->uso == HID_USO_X && c->relativo) ihid_f_de(&m->x, c);
            else if (c->uso == HID_USO_Y && c->relativo) ihid_f_de(&m->y, c);
            else if (c->uso == HID_USO_RODA) ihid_f_de(&m->roda, c);
            else if (c->uso == IHID_USO_PAN_H) ihid_f_de(&m->pan, c);
            else if ((c->uso >> 16) == HID_PAGINA_BOTAO && !c->matriz) {
                uint32_t b = c->uso & 0xFFFF;
                if (b >= 1 && b <= 5) { ihid_f_de(&m->botao[b - 1], c); if ((int)b > m->n_botoes) m->n_botoes = (int)b; }
            }
        }
    }
    /* ratón: hacen falta X e Y relativas */
    if (m->ok && !(m->x.ok && m->y.ok)) m->ok = false;
    /* panel: los dedos completos (punta, X e Y) seguidos desde el primero */
    int completos = 0;
    for (int k = 0; k < nd; k++) {
        if (!(p->ponta[k].ok && p->x[k].ok && p->y[k].ok)) break;
        completos++;
    }
    p->n_dedos = completos;
    if (completos == 0) { p->ok = false; return; }
    p->ok = true;
    p->xlmin = p->x[0].lmin; p->xlmax = p->x[0].lmax;
    p->ylmin = p->y[0].lmin; p->ylmax = p->y[0].lmax;
    if (p->xlmax <= p->xlmin || p->ylmax <= p->ylmin) { p->ok = false; return; }
    p->larg_mm10 = ihid_fisico_mm10(&p->x[0]);
    p->alt_mm10 = ihid_fisico_mm10(&p->y[0]);
    /* que la unidad de la y valga lo mismo que la de la x: fator = (alto_fís / ancho_fís) * (ancho_lóg / alto_lóg) */
    p->fator_y = 256;
    if (p->larg_mm10 > 0 && p->alt_mm10 > 0) {
        int32_t lx = p->xlmax - p->xlmin, ly = p->ylmax - p->ylmin;
        /* solo cuentas de 32 bits (el kernel no enlaza la división de 64): alt_mm10 < 10^4 */
        int32_t f = p->alt_mm10 * 256 / p->larg_mm10;
        f = f * (lx / 16 + 1) / (ly / 16 + 1);
        if (f >= 64 && f <= 1024) p->fator_y = f;
    }
    if (p->modo.ok) p->tam_modo = hid_tamanho_informe(d, p->id_modo, true);
    if (p->sup.ok || p->bot.ok) p->tam_sel = hid_tamanho_informe(d, p->id_sel, true);
}

/* El modelo de painel_logica.h para los gestos: rango en unidades del panel, dedos contados por el
 * panel (no por presión), palma por la confianza. */
static inline void ihid_modelo_painel(const ihid_ptp_t *p, painel_modelo_t *m)
{
    painel_modelo_t z = { 0 };
    *m = z;
    m->tipo = 4;   /* PAINEL_I2C de painel.c */
    m->versao = 1;
    m->xmin = 0; m->xmax = p->xlmax - p->xlmin;
    m->ymin = 0; m->ymax = (p->ylmax - p->ylmin) * p->fator_y / 256;
    m->multidedo = true;
    m->largura = true;
    m->larg_palma = 1;   /* q.largura = 1 cuando todo lo que toca es «sin confianza» (la palma) */
    m->clickpad = p->botao[0].ok;   /* D624: la franja del pulgar (el botón lo decide ihid_decodificar) */
}

/* El Feature del modo de entrada (sin el identificador): todo a 0 salvo el modo = 3 (y, si van en el
 * mismo informe, superficie y botón = 1). Devuelve los bytes (sin el id), o -1. */
static inline int ihid_informe_modo(const ihid_ptp_t *p, uint8_t *b, int max)
{
    if (!p->modo.ok) return -1;
    int n = p->tam_modo - (p->id_modo ? 1 : 0);
    if (p->tam_modo <= 0 || n <= 0) n = (p->modo.bit + p->modo.tam + 7) / 8;
    if (n > max) return -1;
    for (int i = 0; i < n; i++) b[i] = 0;
    for (uint32_t i = 0; i < p->modo.tam && i < 8; i++)
        if (IHID_MODO_PTP & (1u << i)) b[(p->modo.bit + i) >> 3] |= (uint8_t)(1u << ((p->modo.bit + i) & 7));
    if (p->id_sel == p->id_modo) {
        if (p->sup.ok && p->sup.bit / 8 < (uint32_t)n) b[p->sup.bit >> 3] |= (uint8_t)(1u << (p->sup.bit & 7));
        if (p->bot.ok && p->bot.bit / 8 < (uint32_t)n) b[p->bot.bit >> 3] |= (uint8_t)(1u << (p->bot.bit & 7));
    }
    return n;
}

/* El Feature del informe selectivo (si va aparte): superficie y botón = 1. */
static inline int ihid_informe_seletivo(const ihid_ptp_t *p, uint8_t *b, int max)
{
    if (!(p->sup.ok || p->bot.ok) || p->id_sel == p->id_modo) return -1;
    int n = p->tam_sel - (p->id_sel ? 1 : 0);
    if (n <= 0 || n > max) return -1;
    for (int i = 0; i < n; i++) b[i] = 0;
    if (p->sup.ok) b[p->sup.bit >> 3] |= (uint8_t)(1u << (p->sup.bit & 7));
    if (p->bot.ok) b[p->bot.bit >> 3] |= (uint8_t)(1u << (p->bot.bit & 7));
    return n;
}

/* ------------------------------------------------------------ decodificar */

#define IHID_CONTATOS 10
typedef struct {
    bool    usado, ponta, confia;
    int32_t ident, x, y;
} ihid_contato_t;

typedef struct {
    ihid_contato_t c[IHID_CONTATOS];
    int      esperados, vistos;   /* «hybrid»: contactos del cuadro y cuántos han llegado */
    int32_t  primario;            /* identificador del dedo que mueve el puntero (-1 = ninguno) */
    uint8_t  botao_fis;           /* lo que se manda por el botón del clickpad mientras se pulsa */
    bool     pulsado;
    uint32_t informes, cuadros, invalidos;
} ihid_ptp_estado_t;

static inline void ihid_ptp_iniciar(ihid_ptp_estado_t *e)
{
    ihid_ptp_estado_t z = { 0 };
    *e = z;
    e->primario = -1;
}

/* Un informe del panel (r apunta al byte siguiente al identificador; n bytes). Devuelve 1 si hay un
 * cuadro completo en q, 0 si falta (modo «hybrid»: el cuadro llega en varios informes) y -1 si el
 * informe no se entiende. */
static inline int ihid_ptp_decodificar(const ihid_ptp_t *p, ihid_ptp_estado_t *e, const uint8_t *r, int n,
                                       painel_quadro_t *q)
{
    e->informes++;
    int cont = p->contagem.ok ? ihid_f_ler(&p->contagem, r, n) : p->n_dedos;
    if (cont < 0 || cont > IHID_CONTATOS) { e->invalidos++; return -1; }
    if (cont > 0 || !p->contagem.ok || e->vistos >= e->esperados) {
        /* comienza un cuadro: lo de antes se olvida (lo que no se repite es que se levantó) */
        for (int i = 0; i < IHID_CONTATOS; i++) e->c[i].usado = false;
        e->esperados = cont;
        e->vistos = 0;
    }
    int neste = e->esperados - e->vistos;
    if (neste > p->n_dedos) neste = p->n_dedos;
    if (neste < 0) neste = 0;
    for (int k = 0; k < neste; k++) {
        int32_t id = p->ident[k].ok ? ihid_f_ler(&p->ident[k], r, n) : k;
        int s;
        for (s = 0; s < IHID_CONTATOS; s++) if (e->c[s].usado && e->c[s].ident == id) break;
        if (s == IHID_CONTATOS) for (s = 0; s < IHID_CONTATOS; s++) if (!e->c[s].usado) break;
        if (s == IHID_CONTATOS) break;
        ihid_contato_t *c = &e->c[s];
        c->usado = true;
        c->ident = id;
        c->ponta = ihid_f_ler(&p->ponta[k], r, n) != 0;
        c->confia = p->confianca[k].ok ? ihid_f_ler(&p->confianca[k], r, n) != 0 : true;
        int32_t x = ihid_f_ler(&p->x[k], r, n), y = ihid_f_ler(&p->y[k], r, n);
        if (x < p->xlmin) x = p->xlmin;
        if (x > p->xlmax) x = p->xlmax;
        if (y < p->ylmin) y = p->ylmin;
        if (y > p->ylmax) y = p->ylmax;
        c->x = x - p->xlmin;
        c->y = (y - p->ylmin) * p->fator_y / 256;
    }
    e->vistos += neste;
    /* Botones del panel de precisión (especificación de Microsoft; Linux v4.20+, hid-multitouch.c,
     * MT_QUIRK_WIN8_PTP_BUTTONS): Button 1 = el del clickpad; Button 2 y 3 = los botones físicos externos
     * IZQUIERDO y DERECHO (no «secundario/medio» como en un ratón). El U7411 (Synaptics 06cb:ce2b) solo
     * trae 2 y 3: con el mapa de ratón el izquierdo salía como derecho y el derecho como medio. */
    uint8_t fis = 0, ext = 0;
    if (p->botao[0].ok && ihid_f_ler(&p->botao[0], r, n)) fis = 1;
    if (p->botao[1].ok && ihid_f_ler(&p->botao[1], r, n)) ext |= PNL_ESQ;
    if (p->botao[2].ok && ihid_f_ler(&p->botao[2], r, n)) ext |= PNL_DIR;
    if (e->vistos < e->esperados) return 0;
    /* el cuadro: dedos con punta y confianza; el primario, el mismo mientras siga */
    painel_quadro_t z = { 0 };
    *q = z;
    q->largura = 0;
    int dedos = 0, sin_conf = 0, prim = -1, menor = -1;
    for (int s = 0; s < IHID_CONTATOS; s++) {
        ihid_contato_t *c = &e->c[s];
        if (!c->usado || !c->ponta) continue;
        if (!c->confia) { sin_conf++; continue; }
        dedos++;
        if (c->ident == e->primario) prim = s;
        if (menor < 0 || c->ident < e->c[menor].ident) menor = s;
    }
    if (prim < 0) prim = menor;
    e->primario = prim >= 0 ? e->c[prim].ident : -1;
    q->dedos = dedos;
    if (prim >= 0) { q->x = e->c[prim].x; q->y = e->c[prim].y; q->z = 64; }
    else if (sin_conf) { q->dedos = 1; q->largura = 1; }   /* solo la palma: un contacto que no cuenta */
    if (dedos >= 2) {
        for (int s = 0; s < IHID_CONTATOS; s++)
            if (s != prim && e->c[s].usado && e->c[s].ponta && e->c[s].confia) { q->tem2 = true; q->x2 = e->c[s].x; q->y2 = e->c[s].y; break; }
    }
    /* clickpad: al pulsar se decide qué botón es (dos dedos o la esquina inferior derecha = derecho)
     * y se mantiene hasta soltar */
    if (fis && !e->pulsado) {
        /* D624: con el dedo más bajo (el pulgar que pulsa en la zona de los botones mientras el índice descansa
         * arriba: su mitad decide; fuera de esa zona, dos dedos = derecho) */
        int32_t xm = p->xlmax - p->xlmin, ym = (p->ylmax - p->ylmin) * p->fator_y / 256;
        int baixo = prim;
        for (int s = 0; s < IHID_CONTATOS; s++)
            if (e->c[s].usado && e->c[s].ponta && e->c[s].confia && (baixo < 0 || e->c[s].y > e->c[baixo].y)) baixo = s;
        e->botao_fis = baixo >= 0 ? pnl_botao_clickpad_xy(xm / 2 + 1, ym * 4 / 5 + 1, dedos, e->c[baixo].x, e->c[baixo].y)
                                  : PNL_ESQ;
        e->pulsado = true;
    } else if (!fis) {
        e->pulsado = false;
        e->botao_fis = 0;
    }
    q->botoes = (uint8_t)(e->botao_fis | ext);   /* los externos, tal cual mientras se pulsan */
    e->cuadros++;
    return 1;
}

/* Un informe del ratón: movimiento (y hacia abajo), rueda (+ hacia abajo, como mouse_painel),
 * rueda horizontal (+ a la derecha) y botones. */
static inline void ihid_rato_decodificar(const ihid_rato_t *m, const uint8_t *r, int n, int *dx, int *dy,
                                         int *rv, int *rh, uint8_t *bot)
{
    *dx = ihid_f_ler(&m->x, r, n);
    *dy = ihid_f_ler(&m->y, r, n);
    *rv = m->roda.ok ? -ihid_f_ler(&m->roda, r, n) : 0;
    *rh = m->pan.ok ? ihid_f_ler(&m->pan, r, n) : 0;
    uint8_t b = 0;
    if (ihid_f_ler(&m->botao[0], r, n)) b |= PNL_ESQ;
    if (ihid_f_ler(&m->botao[1], r, n)) b |= PNL_DIR;
    if (ihid_f_ler(&m->botao[2], r, n)) b |= PNL_MEIO;
    *bot = b;
}

/* Lo que se lee del registro de entrada: 2 bytes de tamaño (incluidos) y el informe. Devuelve el
 * tamaño útil (sin esos 2 bytes), 0 si no hay informe (tamaño 0: nada pendiente o fin de un
 * reinicio) o -1 si el tamaño no encaja. */
static inline int ihid_entrada_tam(const uint8_t *b, int n, const ihid_desc_t *d)
{
    if (n < 2) return -1;
    int t = ihid_le16(b);
    if (t == 0 || t == 2) return 0;
    if (t == 0xFFFF) return 0;          /* algunos dispositivos sin nada pendiente */
    if (t < 3 || t > d->max_ent || t > n) return -1;
    return t - 2;
}

#endif
