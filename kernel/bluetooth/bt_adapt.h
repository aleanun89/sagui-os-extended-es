// SPDX-License-Identifier: GPL-2.0-or-later
/* bt_adapt.h - varios adaptadores Bluetooth en el mismo PC (D516): la lista, cuál está activo y cuál toca después.
 *
 * La pila (bt_hci.c, bt_gestor.c...) atiende a UN controlador cada vez. En un portátil puede haber varios a la vez
 * (el Intel integrado 8087:0026, el del pincho AIC8800 a69c:8d81, un CSR8510...). Antes el primero que se
 * enumeraba se quedaba con la pila y los demás se ignoraban para siempre. Ahora:
 *   - cada adaptador entra en la lista con su número fijo (hci0, hci1...: el hueco que ocupa) y su estado;
 *   - solo uno está ACTIVO (el que tiene la pila); los demás ESPERAN;
 *   - si el activo falla (firmware o inicio HCI) queda en FALLÓ y se pasa al siguiente que espera;
 *   - si se retira, su hueco (y su número) queda libre para el siguiente que llegue, y se pasa al siguiente que espera;
 *   - la persona puede elegir otro (orden «bluetooth usar N»): el activo vuelve a esperar y el elegido se activa.
 * El firmware lo decide el VID:PID de cada adaptador al activarlo, y la pila se reinicia entera en cada cambio
 * (bt_hci_iniciar, bt_fw_reiniciar): nada de uno se manda al otro. Un mismo dispositivo USB (mismo puntero) no
 * entra dos veces. Lógica pura (sin USB): la prueba tests/bt_adapt_unidad.c la usa con adaptadores simulados. */
#ifndef SAGUI_BT_ADAPT_H
#define SAGUI_BT_ADAPT_H
#include "bt.h"

#define BT_MAX_ADAPT 4

#define BTAD_LIVRE    0   /* hueco sin adaptador */
#define BTAD_ESPERA   1   /* enchufado, sin la pila */
#define BTAD_ATIVO    2   /* tiene la pila (iniciando o listo) */
#define BTAD_FALHOU   3   /* su firmware o su inicio fallaron: no se reintenta solo */

typedef struct {
    uint8_t  estado;
    const void *chave;        /* el dispositivo USB (solo para reconocerlo) */
    uint16_t vid, pid;
    bool     composto;        /* Bluetooth de un compuesto con Wi-Fi (AIC8800) */
    char     nome[40];
    char     motivo[64];      /* por qué falló */
} bt_ad_t;

typedef struct {
    bt_ad_t v[BT_MAX_ADAPT];
    int ativo;                /* índice del activo o -1 */
} bt_ads_t;

static inline void bt_ad_iniciar(bt_ads_t *a) { memset(a, 0, sizeof *a); a->ativo = -1; }

static inline int bt_ad_achar(const bt_ads_t *a, const void *chave)
{
    for (int i = 0; i < BT_MAX_ADAPT; i++) if (a->v[i].estado != BTAD_LIVRE && a->v[i].chave == chave) return i;
    return -1;
}

/* Un adaptador nuevo: su hueco (= hciN), o -1 si ya estaba (no se registra dos veces) o no cabe (-2). */
static inline int bt_ad_juntar(bt_ads_t *a, const void *chave, uint16_t vid, uint16_t pid, bool composto, const char *nome)
{
    if (bt_ad_achar(a, chave) >= 0) return -1;
    for (int i = 0; i < BT_MAX_ADAPT; i++) {
        if (a->v[i].estado != BTAD_LIVRE) continue;
        bt_ad_t *x = &a->v[i];
        memset(x, 0, sizeof *x);
        x->estado = BTAD_ESPERA;
        x->chave = chave; x->vid = vid; x->pid = pid; x->composto = composto;
        bt_copia(x->nome, nome ? nome : "", sizeof x->nome);
        return i;
    }
    return -2;
}

/* El siguiente que debe tener la pila si no hay activo: el primero que espera (por número). -1 = ninguno. */
static inline int bt_ad_proximo(const bt_ads_t *a)
{
    if (a->ativo >= 0) return -1;
    for (int i = 0; i < BT_MAX_ADAPT; i++) if (a->v[i].estado == BTAD_ESPERA) return i;
    return -1;
}

static inline void bt_ad_ativar(bt_ads_t *a, int i)
{
    if (i < 0 || i >= BT_MAX_ADAPT || a->v[i].estado == BTAD_LIVRE) return;
    if (a->ativo >= 0 && a->ativo != i && a->v[a->ativo].estado == BTAD_ATIVO) a->v[a->ativo].estado = BTAD_ESPERA;
    a->v[i].estado = BTAD_ATIVO;
    a->v[i].motivo[0] = 0;
    a->ativo = i;
}

/* El activo falló: queda marcado y sin pila (el que llama cierra el dispositivo y pide bt_ad_proximo). */
static inline void bt_ad_falhou(bt_ads_t *a, const char *motivo)
{
    if (a->ativo < 0) return;
    a->v[a->ativo].estado = BTAD_FALHOU;
    bt_copia(a->v[a->ativo].motivo, motivo ? motivo : "", sizeof a->v[a->ativo].motivo);
    a->ativo = -1;
}

/* Se retiró: hueco libre. Devuelve true si era el activo (hay que cerrar la pila y buscar otro). */
static inline bool bt_ad_retirar(bt_ads_t *a, const void *chave)
{
    int i = bt_ad_achar(a, chave);
    if (i < 0) return false;
    bool era = a->ativo == i;
    memset(&a->v[i], 0, sizeof a->v[i]);
    if (era) a->ativo = -1;
    return era;
}

/* La persona elige el adaptador «i» (también uno que falló: se reintenta). 0 = hay que cambiar (el que llama cierra la
 * pila y hace bt_ad_ativar(i), que deja el anterior esperando); 1 = ya era el activo; <0 = no existe. */
static inline int bt_ad_escolher(const bt_ads_t *a, int i)
{
    if (i < 0 || i >= BT_MAX_ADAPT || a->v[i].estado == BTAD_LIVRE) return -1;
    return a->ativo == i ? 1 : 0;
}

static inline int bt_ad_contar(const bt_ads_t *a)
{
    int n = 0;
    for (int i = 0; i < BT_MAX_ADAPT; i++) if (a->v[i].estado != BTAD_LIVRE) n++;
    return n;
}

#endif
