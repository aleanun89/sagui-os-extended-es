// SPDX-License-Identifier: GPL-2.0-or-later
/* wifi_multi_logica.h - las decisiones de varios adaptadores Wi-Fi a la vez (D604), sin estado ni
 * dependencias del kernel: se compilan también en el anfitrión (tests/recursos/wifi_multi_anfitriao.c,
 * tests/h604_multi_wifi.py).
 *
 *   - wm_grupo_usb / WM_GRUPO_PCI: el driver de cada adaptador. Los drivers son de una tarjeta cada uno
 *     (búferes estáticos, funciones sin contexto), así que solo un adaptador por grupo;
 *   - wm_escolher: el hueco (wlan0..wlan3) de un adaptador que aparece;
 *   - wm_principal: el adaptador de las órdenes sin «-i» y de la bandeja;
 *   - wm_indice_nome: «wlanN» -> N;
 *   - wm_perfil_serve: si una red recordada sirve para conectarse sola con este adaptador. */
#ifndef SAGUI_WIFI_MULTI_LOGICA_H
#define SAGUI_WIFI_MULTI_LOGICA_H

#include "wifi_usb_logica.h"

enum {
    WM_GRUPO_NENHUM = 0,
    WM_GRUPO_R88E,      /* rtl8188eu.c: RTL8188EU y RTL8188CU/8192CU (comparten búferes) */
    WM_GRUPO_RT28,      /* rt2870.c */
    WM_GRUPO_AIC,       /* aic8800.c */
    WM_GRUPO_PCI,       /* ar9485.c, ar5008.c o wifi_iwlwifi.c: una tarjeta interna (wifi_pci_iniciar busca una) */
};

static inline unsigned char wm_grupo_usb(int familia)
{
    switch (familia) {
    case WUSB_RTL8188EU:
    case WUSB_RTL8192CU: return WM_GRUPO_R88E;
    case WUSB_RT2870:    return WM_GRUPO_RT28;
    case WUSB_AIC8800:   return WM_GRUPO_AIC;
    default:             return WM_GRUPO_NENHUM;
    }
}

typedef struct {
    bool          criado;   /* el hueco tiene estado (y tarea) de antes */
    bool          usado;    /* hay un adaptador en él ahora */
    unsigned char grupo;    /* el driver del último adaptador que lo usó */
} wm_hueco_t;

#define WM_YA_HAY  (-1)     /* ya hay un adaptador con ese driver */
#define WM_LLENO   (-2)     /* no queda hueco */

/* El hueco para un adaptador del grupo dado: primero el que dejó libre uno del mismo driver (el pincho
 * que vuelve tras cargar el firmware conserva su wlanN y su tarea), luego uno sin estrenar, luego
 * cualquiera libre. */
static inline int wm_escolher(const wm_hueco_t *h, int n, unsigned char grupo)
{
    if (grupo == WM_GRUPO_NENHUM) return WM_LLENO;
    for (int i = 0; i < n; i++) if (h[i].usado && h[i].grupo == grupo) return WM_YA_HAY;
    for (int i = 0; i < n; i++) if (h[i].criado && !h[i].usado && h[i].grupo == grupo) return i;
    for (int i = 0; i < n; i++) if (!h[i].criado) return i;
    for (int i = 0; i < n; i++) if (!h[i].usado) return i;
    return WM_LLENO;
}

typedef struct {
    bool          presente;   /* hay adaptador (aunque haya fallado) */
    bool          usavel;     /* listo, conectando o conectado */
    bool          conectado;
    unsigned int  metrica;    /* la de su interfaz: menor = preferido */
} wm_cand_t;

/* ¿a (índice ia) es mejor principal que b (ib)? */
static inline bool wm_melhor(const wm_cand_t *a, int ia, const wm_cand_t *b, int ib)
{
    if (a->conectado != b->conectado) return a->conectado;
    if (a->usavel != b->usavel) return a->usavel;
    if (a->metrica != b->metrica) return a->metrica < b->metrica;
    return ia < ib;
}

/* El principal: -1 = ninguno presente. */
static inline int wm_principal(const wm_cand_t *c, int n)
{
    int k = -1;
    for (int i = 0; i < n; i++)
        if (c[i].presente && (k < 0 || wm_melhor(&c[i], i, &c[k], k))) k = i;
    return k;
}

/* «wlan0»..«wlan9» -> 0..9; si no, -1. */
static inline int wm_indice_nome(const char *s)
{
    if (!s || s[0] != 'w' || s[1] != 'l' || s[2] != 'a' || s[3] != 'n') return -1;
    if (s[4] < '0' || s[4] > '9' || s[5]) return -1;
    return s[4] - '0';
}

/* ¿Puede este adaptador conectarse SOLO a esta red recordada?
 *   ligada      la MAC del adaptador al que la persona ligó la red (NULL = vale para cualquiera);
 *   mac         la del adaptador que busca;
 *   aberta      la red no tiene contraseña;
 *   conhecido   la MAC está en las líneas «adaptador» del wifi.conf (ya se conectó con él a mano);
 *   ha_lista    el wifi.conf tiene alguna línea «adaptador» (los de antes de la D604, no);
 *   presentes   adaptadores Wi-Fi presentes ahora;
 *   outro       otro adaptador ya está conectado (o conectándose) a esta red.
 * Reglas (D604): una red ligada, solo con su adaptador; una que vale para cualquiera no se repite en un
 * segundo adaptador; y un adaptador nuevo (que la persona no usó nunca a mano) no se conecta solo a una
 * red abierta. Con un solo adaptador y un wifi.conf de antes, todo como antes. */
static inline bool wm_perfil_serve(const unsigned char *ligada, const unsigned char *mac, bool aberta, bool conhecido,
                                   bool ha_lista, int presentes, bool outro)
{
    if (ligada) {
        for (int i = 0; i < 6; i++) if (ligada[i] != mac[i]) return false;
        return true;
    }
    if (outro) return false;
    if (aberta && !conhecido && (ha_lista || presentes > 1)) return false;
    return true;
}

#endif
