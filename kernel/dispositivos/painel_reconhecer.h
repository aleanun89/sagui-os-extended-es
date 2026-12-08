// SPDX-License-Identifier: GPL-3.0-only
/* painel_reconhecer.h - reconocer el panel táctil PS/2 por sus respuestas (D407, rehecho en D624).
 *
 * La parte pura de painel.c: las órdenes al ratón van por funciones que da quien llama (en el kernel,
 * i8042.c; en el PC, tests/painel_unidad.c con un panel simulado byte a byte). Así se prueba en el PC lo
 * que pasa con un Synaptics que tarda en contestar al reinicio, con bytes tardíos en la cola o con un
 * ratón PS/2 de siempre.
 *
 * Orden (D624, el mismo que usa la guía de Synaptics y que siguen Linux y los BSD):
 *   1. «identificar» de Synaptics: cuatro E8 con el argumento 0x00 y E9; el byte del medio es 0x47;
 *   2. F6 (la resolución vuelve a la de serie) y el «informe E6» (E6 x3 + E9): golpe mágico de Elantech
 *      (3C 03 C8/00) o ALPS (00 00 0A/64) -> informe E7;
 *   3. si algo no contestó (ni FA ni los tres bytes), se reinicia el ratón (FF, y hasta 2 s para AA 00:
 *      algunos Synaptics tardan casi 1 s), se tira lo que quede en la cola y se prueba una vez más.
 * Cada salida deja una línea [PAINEL] con los bytes que llegaron: con un dmesg basta para saber qué contestó
 * el panel. Fuentes: «Synaptics PS/2 TouchPad Interfacing Guide» (PN 511-000275-01) y lo dicho en
 * painel_logica.h; el código es propio. */
#ifndef SAGUI_PAINEL_RECONHECER_H
#define SAGUI_PAINEL_RECONHECER_H
#include "painel_logica.h"
#ifdef SAGUI_KERNEL
int snformatar(char *dst, size_t max, const char *fmt, ...);
#define PNL_FMT snformatar
#else
#include <stdio.h>
#include <string.h>
#define PNL_FMT snprintf
#endif

/* Lo que tiene que dar quien llama. Todo con las interrupciones apagadas (en el kernel). */
typedef struct {
    void *ctx;
    int  (*cmd)(void *ctx, uint8_t c);          /* manda c al ratón: su respuesta (0xFA = ACK) o -1 */
    int  (*ler)(void *ctx, uint32_t ms);        /* un byte del ratón en ms, o -1 */
    int  (*purgar)(void *ctx);                  /* tira lo que quede en la cola (~20 ms sin nada); cuántos */
    uint32_t (*ms)(void *ctx);                  /* reloj en ms (para medir el reinicio) */
    void (*log)(void *ctx, const char *linha);  /* una línea del registro (sin \n) */
} pnl_ps2_t;

/* El resultado: el modelo reconocido, el nombre para la consola y lo que contestó (diagnóstico). */
typedef struct {
    int      tipo;          /* PAINEL_* (NENHUM = ratón PS/2) */
    char     nome[40];
    uint32_t alps_firma;
    int      tentativas;    /* 1 o 2 (2 = hubo que reiniciar) */
    int      reset_ms;      /* lo que tardó AA 00 tras FF (-1 = no se reinició) */
    int      sem_resposta;  /* órdenes sin FA o lecturas que no llegaron */
    int      tardios;       /* bytes tardíos tirados de la cola */
} pnl_rec_t;

#define PNL_MS_ACK       500   /* espera de la respuesta a una orden */
#define PNL_MS_RESET    2000   /* espera de AA tras FF (la guía da hasta ~1 s; con margen) */

static inline void pnl_rlog(const pnl_ps2_t *io, const char *l) { if (io->log) io->log(io->ctx, l); }

static inline bool pnl_rcmd(const pnl_ps2_t *io, pnl_rec_t *r, uint8_t c)
{
    if (io->cmd(io->ctx, c) == 0xFA) return true;
    r->sem_resposta++;
    return false;
}

/* E9 (estado): ACK y tres bytes. */
static inline bool pnl_restado(const pnl_ps2_t *io, pnl_rec_t *r, uint8_t b[3])
{
    if (!pnl_rcmd(io, r, 0xE9)) return false;
    for (int i = 0; i < 3; i++) {
        int v = io->ler(io->ctx, PNL_MS_ACK);
        if (v < 0) { r->sem_resposta++; return false; }
        b[i] = (uint8_t)v;
    }
    return true;
}

/* Orden especial de Synaptics (y Elantech v2): E6 para separar (como hace Linux) y el argumento en cuatro E8 de
 * dos bits. */
static inline bool pnl_respecial(const pnl_ps2_t *io, pnl_rec_t *r, uint8_t arg)
{
    uint8_t a[4];
    syn_argumentos(arg, a);
    if (!pnl_rcmd(io, r, 0xE6)) return false;
    for (int i = 0; i < 4; i++)
        if (!pnl_rcmd(io, r, 0xE8) || !pnl_rcmd(io, r, a[i])) return false;
    return true;
}

static inline bool pnl_rconsulta_syn(const pnl_ps2_t *io, pnl_rec_t *r, uint8_t q, uint8_t b[3])
{
    return pnl_respecial(io, r, q) && pnl_restado(io, r, b);
}

static inline bool pnl_rtres(const pnl_ps2_t *io, pnl_rec_t *r, uint8_t c, uint8_t b[3])
{
    return pnl_rcmd(io, r, c) && pnl_rcmd(io, r, c) && pnl_rcmd(io, r, c) && pnl_restado(io, r, b);
}

static inline bool pnl_rconsulta_elan(const pnl_ps2_t *io, pnl_rec_t *r, uint8_t q, uint8_t b[3])
{
    return pnl_rcmd(io, r, 0xF8) && pnl_rcmd(io, r, q) && pnl_restado(io, r, b);
}

/* FF: ACK, AA (autoprueba bien) y 00 (identificador). Devuelve los ms hasta AA, o -1. */
static inline int pnl_rreiniciar(const pnl_ps2_t *io, pnl_rec_t *r, char *l, size_t nl)
{
    uint32_t t0 = io->ms(io->ctx);
    int ack = io->cmd(io->ctx, 0xFF);
    int aa = -1, id = -1;
    if (ack == 0xFA) {
        aa = io->ler(io->ctx, PNL_MS_RESET);
        if (aa >= 0) id = io->ler(io->ctx, PNL_MS_ACK);
    }
    int ms = (int)(io->ms(io->ctx) - t0);
    PNL_FMT(l, nl, "[PAINEL] reinicio del raton (FF): %x %x %x en %d ms%s", (unsigned)ack, (unsigned)aa, (unsigned)id, ms,
            ack == 0xFA && aa == 0xAA ? "" : " (no contesta AA 00)");
    pnl_rlog(io, l);
    if (ack != 0xFA || aa != 0xAA) { r->sem_resposta++; return -1; }
    return ms;
}

/* Synaptics: ya identificado (id = respuesta a 0x00). Rellena el modelo; NENHUM si no se usa. */
static inline int pnl_rsynaptics(const pnl_ps2_t *io, pnl_rec_t *r, painel_modelo_t *m, const uint8_t id[3], char *l, size_t nl)
{
    int ma = id[2] & 0x0F, me = id[0];
    uint8_t firma = id[1];
    bool compat = firma != 0x47;
    uint8_t c[3];
    if (ma < 4 && !compat) {
        PNL_FMT(r->nome, sizeof r->nome, "Synaptics %d.%d (antiguo)", ma, me);
        PNL_FMT(l, nl, "[PAINEL] Synaptics %d.%d (id %02x %02x %02x): version anterior a la 4, se queda como raton PS/2",
                ma, me, id[0], id[1], id[2]);
        pnl_rlog(io, l);
        return PAINEL_NENHUM;
    }
    if (!pnl_rconsulta_syn(io, r, 0x02, c)) {
        PNL_FMT(r->nome, sizeof r->nome, "Synaptics %d.%d (sin capacidades)", ma, me);
        PNL_FMT(l, nl, "[PAINEL] Synaptics %d.%d: no contesta a las capacidades (0x02), se queda como raton PS/2", ma, me);
        pnl_rlog(io, l);
        return PAINEL_NENHUM;
    }
    uint32_t cap = (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
    if (compat && c[1] != firma) {   /* D624: el compatible tiene que repetir la firma en las capacidades */
        PNL_FMT(r->nome, sizeof r->nome, "compatible Synaptics %02x (raro)", firma);
        PNL_FMT(l, nl, "[PAINEL] compatible Synaptics (firma %02x, id %02x %02x %02x): capacidades %02x %02x %02x sin la firma, "
                "se queda como raton PS/2", firma, id[0], id[1], id[2], c[0], c[1], c[2]);
        pnl_rlog(io, l);
        return PAINEL_NENHUM;
    }
    if (!SYN_CAP_EXTENDIDA(cap)) {
        PNL_FMT(r->nome, sizeof r->nome, "Synaptics %d.%d (sin W)", ma, me);
        PNL_FMT(l, nl, "[PAINEL] Synaptics %d.%d: capacidades %06x sin modo W, se queda como raton PS/2", ma, me, cap);
        pnl_rlog(io, l);
        return PAINEL_NENHUM;
    }
    int nq = SYN_CAP_N_CONSULTAS(cap);
    uint8_t e9[3] = { 0, 0, 0 }, e[3] = { 0, 0, 0 }, mx[3], mn[3], mo[3] = { 0, 0, 0 };
    uint32_t e09 = 0, e0c = 0;
    if (nq >= 1 && pnl_rconsulta_syn(io, r, 0x09, e9)) e09 = (uint32_t)e9[0] << 16 | (uint32_t)e9[1] << 8 | e9[2];
    if (nq >= 4 && pnl_rconsulta_syn(io, r, 0x0C, e)) e0c = (uint32_t)e[0] << 16 | (uint32_t)e[1] << 8 | e[2];
    /* 0x0D (máximos) y 0x0F (mínimos): con «máximos» en 0x0C basta (algunos dicen menos consultas de las que tienen) */
    bool tem_max = SYN_E0C_MAXIMOS(e0c) && pnl_rconsulta_syn(io, r, 0x0D, mx);
    bool tem_min = nq >= 7 && SYN_E0C_MINIMOS(e0c) && pnl_rconsulta_syn(io, r, 0x0F, mn);
    pnl_rconsulta_syn(io, r, 0x03, mo);
    m->firma = firma;
    syn_modelo(m, ma, me, cap, e0c, tem_max ? mx : NULL, tem_min ? mn : NULL);
    if (compat) PNL_FMT(r->nome, sizeof r->nome, "compatible Synaptics %d.%d (%02x)", ma, me, firma);
    else PNL_FMT(r->nome, sizeof r->nome, "Synaptics %d.%d%s", ma, me, m->clickpad ? " (clickpad)" : "");
    PNL_FMT(l, nl, "[PAINEL] %s %d.%d: id %02x %02x %02x, modelo %02x%02x%02x, capacidades %06x/%06x/%06x, "
            "x %d-%d y 0-%d%s%s%s%s%s%s",
            compat ? "compatible Synaptics" : "Synaptics", ma, me, id[0], id[1], id[2], mo[0], mo[1], mo[2], cap, e09, e0c,
            m->xmin, m->xmax, m->ymax,
            m->multidedo ? ", varios dedos" : "", m->agm ? ", AGM (dos dedos)" : "", m->clickpad ? ", clickpad" : "",
            m->boton_medio ? ", boton central" : "", m->passthrough ? ", palanca" : "",
            m->intertouch ? ", intertouch (tambien RMI4 por SMBus)" : "");
    pnl_rlog(io, l);
    return PAINEL_SYNAPTICS;
}

static inline int pnl_relantech(const pnl_ps2_t *io, pnl_rec_t *r, painel_modelo_t *m, char *l, size_t nl)
{
    uint8_t fw[3], id[3];
    if (!pnl_rconsulta_syn(io, r, 0x01, fw)) {
        PNL_FMT(r->nome, sizeof r->nome, "Elantech (sin firmware)");
        pnl_rlog(io, "[PAINEL] Elantech: no responde a la version del firmware, se queda como raton PS/2");
        return PAINEL_NENHUM;
    }
    uint32_t f = (uint32_t)fw[0] << 16 | (uint32_t)fw[1] << 8 | fw[2];
    int hw = elan_versao_hw(f);
    bool tem_id = hw >= 3 && pnl_rconsulta_elan(io, r, 0x00, id);
    int tipo = PAINEL_NENHUM;
    if (hw && elan_modelo(m, f, tem_id ? id : NULL)) {
        tipo = PAINEL_ELANTECH;
        PNL_FMT(r->nome, sizeof r->nome, "Elantech v%d (fw %06x)", hw, f);
    } else {
        PNL_FMT(r->nome, sizeof r->nome, "Elantech fw %06x (no soportado)", f);
    }
    PNL_FMT(l, nl, "[PAINEL] Elantech: firmware %06x, hardware v%d, %dx%d%s", f, hw, m->xmax, m->ymax,
            tipo ? "" : ": se queda como raton PS/2 (v1 o desconocido)");
    pnl_rlog(io, l);
    return tipo;
}

static inline int pnl_ralps(const pnl_ps2_t *io, pnl_rec_t *r, painel_modelo_t *m, const uint8_t r6[3], char *l, size_t nl)
{
    uint8_t e7[3];
    pnl_rcmd(io, r, 0xF6);
    if (!pnl_rtres(io, r, 0xE7, e7)) {
        PNL_FMT(r->nome, sizeof r->nome, "ALPS (sin E7)");
        pnl_rlog(io, "[PAINEL] ALPS: sin informe E7, se queda como raton PS/2");
        return PAINEL_NENHUM;
    }
    r->alps_firma = (uint32_t)e7[0] << 16 | (uint32_t)e7[1] << 8 | e7[2];
    int tipo = PAINEL_NENHUM;
    if (alps_modelo(m, e7)) {
        tipo = PAINEL_ALPS;
        PNL_FMT(r->nome, sizeof r->nome, "ALPS v2 (%02x %02x %02x)", e7[0], e7[1], e7[2]);
    } else {
        PNL_FMT(r->nome, sizeof r->nome, "ALPS %02x %02x %02x (no soportado)", e7[0], e7[1], e7[2]);
    }
    PNL_FMT(l, nl, "[PAINEL] ALPS: E6 %02x %02x %02x, E7 %02x %02x %02x%s", r6[0], r6[1], r6[2], e7[0], e7[1], e7[2],
            tipo ? ": protocolo v2" : ": no es un v2 conocido, se queda como raton PS/2");
    pnl_rlog(io, l);
    return tipo;
}

/* Reconoce el panel. Deja el ratón como esté (quien llama hace F6 o pasa al modo absoluto). */
static inline int pnl_reconhecer(const pnl_ps2_t *io, painel_modelo_t *m, pnl_rec_t *r)
{
    char l[240];
    memset(m, 0, sizeof *m);
    memset(r, 0, sizeof *r);
    r->reset_ms = -1;
    PNL_FMT(r->nome, sizeof r->nome, "nenhum");
    for (int t = 0; t < 2; t++) {
        r->tentativas = t + 1;
        if (t == 1) {
            r->reset_ms = pnl_rreiniciar(io, r, l, sizeof l);
            int n = io->purgar(io->ctx);
            r->tardios += n;
            if (!pnl_rcmd(io, r, 0xF6)) {
                pnl_rlog(io, "[PAINEL] tras el reinicio no contesta a F6: se queda como raton PS/2");
                return PAINEL_NENHUM;
            }
        }
        int falhas0 = r->sem_resposta;
        /* 1. Synaptics: cuatro E8 00 y E9 (sin E6 delante: la orden anterior es F6 o F5) */
        uint8_t id[3] = { 0, 0, 0 };
        bool id_ok = true;
        for (int i = 0; i < 4 && id_ok; i++) id_ok = pnl_rcmd(io, r, 0xE8) && pnl_rcmd(io, r, 0x00);
        id_ok = id_ok && pnl_restado(io, r, id);
        if (id_ok && syn_firma_ok(id[1])) {
            r->tipo = pnl_rsynaptics(io, r, m, id, l, sizeof l);
            return r->tipo;
        }
        /* 2. F6 y el informe E6: Elantech o ALPS */
        r->tardios += io->purgar(io->ctx);
        uint8_t r6[3] = { 0, 0, 0 };
        bool e6_ok = pnl_rcmd(io, r, 0xF6) && pnl_rtres(io, r, 0xE6, r6);
        if (e6_ok && elan_magico(r6)) { r->tipo = pnl_relantech(io, r, m, l, sizeof l); return r->tipo; }
        if (e6_ok && alps_e6(r6)) { r->tipo = pnl_ralps(io, r, m, r6, l, sizeof l); return r->tipo; }
        int tard = io->purgar(io->ctx);
        r->tardios += tard;
        bool limpo = r->sem_resposta == falhas0 && id_ok && e6_ok && tard == 0;
        PNL_FMT(l, sizeof l,
                "[PAINEL] intento %d: identificar Synaptics %s (%02x %02x %02x), informe E6 %s (%02x %02x %02x), %d sin respuesta, "
                "%d bytes tardios%s",
                t + 1, id_ok ? "contesta" : "NO contesta", id[0], id[1], id[2], e6_ok ? "contesta" : "NO contesta",
                r6[0], r6[1], r6[2], r->sem_resposta - falhas0, tard,
                limpo ? ": raton PS/2 comun (ni Synaptics, ni ALPS, ni Elantech)" : t == 0 ? ": se reinicia y se prueba otra vez" :
                ": se queda como raton PS/2");
        pnl_rlog(io, l);
        if (limpo) return PAINEL_NENHUM;
    }
    return PAINEL_NENHUM;
}

#endif
