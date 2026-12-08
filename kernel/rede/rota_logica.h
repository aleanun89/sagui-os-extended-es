// SPDX-License-Identifier: GPL-2.0-or-later
/* rota_logica.h - la elección de la ruta por defecto entre varias interfaces (D445) y la prioridad
 * guardada de cada una en rede.conf (D604), sin estado ni dependencias del kernel: se compila también
 * en el anfitrión (tests/recursos/wifi_multi_anfitriao.c, tests/h604_multi_wifi.py).
 *
 * rede.conf (/etc/rede.conf con la configuración de la máquina separada, D371; si no,
 * /home/.config/rede.conf), una línea por interfaz, la escriben ifconfig y Configuración > Red:
 *     metrica <MAC aa:bb:cc:dd:ee:ff | nombre eth0, wlan1...> <0..9999>
 * Por MAC, porque los nombres de las Wi-Fi dependen del orden en que aparecen (el pincho antes o después
 * de la tarjeta interna). Lo demás (comentarios con #, líneas desconocidas) se ignora. */
#ifndef SAGUI_ROTA_LOGICA_H
#define SAGUI_ROTA_LOGICA_H

#define ROTA_METRICA_MAX 9999

typedef struct {
    bool         candidata;   /* encendida, con dirección y puerta de enlace */
    bool         usavel;      /* con enlace y no desactivada */
    unsigned int metrica;
} rota_cand_t;

/* ¿a (índice ia) es mejor que b (ib) para la ruta por defecto? Primero las que tienen enlace, luego la
 * métrica menor y, a igualdad, el índice menor (D445). */
static inline bool rota_melhor(const rota_cand_t *a, int ia, const rota_cand_t *b, int ib)
{
    if (a->usavel != b->usavel) return a->usavel;
    if (a->metrica != b->metrica) return a->metrica < b->metrica;
    return ia < ib;
}

/* La interfaz de la ruta por defecto (-1 = ninguna candidata). Si ninguna tiene enlace, la de métrica
 * menor igualmente: con una sola tarjeta sin cable se intenta como antes. */
static inline int rota_padrao(const rota_cand_t *c, int n)
{
    int k = -1;
    for (int i = 0; i < n; i++)
        if (c[i].candidata && (k < 0 || rota_melhor(&c[i], i, &c[k], k))) k = i;
    return k;
}

static inline int rc_hex(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* «aa:bb:cc:dd:ee:ff» (17 caracteres) -> mac. */
static inline bool rc_ler_mac(const char *s, int n, unsigned char mac[6])
{
    if (n != 17) return false;
    for (int i = 0; i < 6; i++) {
        int a = rc_hex(s[3 * i]), b = rc_hex(s[3 * i + 1]);
        if (a < 0 || b < 0 || (i < 5 && s[3 * i + 2] != ':')) return false;
        mac[i] = (unsigned char)(a << 4 | b);
    }
    return true;
}

/* La métrica guardada para la interfaz (nombre y MAC) en el texto de rede.conf; la línea por MAC gana a
 * la del nombre, y la última de cada tipo a las anteriores. false = no hay (o no vale). */
static inline bool rc_metrica_de(const char *t, unsigned int nt, const char *nome, const unsigned char mac[6],
                                 unsigned int *metrica)
{
    bool por_mac = false, achou = false;
    unsigned int i = 0;
    while (i < nt) {
        unsigned int f = i;
        while (f < nt && t[f] != '\n') f++;
        const char *l = t + i;
        int nl = (int)(f - i);
        while (nl && (l[nl - 1] == '\r' || l[nl - 1] == ' ')) nl--;
        i = f + 1;
        if (nl < 10 || l[0] == '#') continue;
        if (l[0] != 'm' || l[1] != 'e' || l[2] != 't' || l[3] != 'r' || l[4] != 'i' || l[5] != 'c' || l[6] != 'a' || l[7] != ' ')
            continue;
        int a = 8, b = a;
        while (b < nl && l[b] != ' ') b++;
        if (b >= nl) continue;
        unsigned int v = 0;
        int c = b + 1, digitos = 0;
        while (c < nl && l[c] >= '0' && l[c] <= '9' && digitos < 5) { v = v * 10 + (unsigned)(l[c] - '0'); c++; digitos++; }
        if (!digitos || c != nl || v > ROTA_METRICA_MAX) continue;
        unsigned char m[6];
        if (rc_ler_mac(l + a, b - a, m)) {
            bool igual = true;
            for (int k = 0; k < 6; k++) if (m[k] != mac[k]) igual = false;
            if (igual) { *metrica = v; por_mac = achou = true; }
        } else if (!por_mac && nome) {
            int k = 0;
            while (nome[k] && a + k < b && l[a + k] == nome[k]) k++;
            if (!nome[k] && a + k == b) { *metrica = v; achou = true; }
        }
    }
    return achou;
}

#endif
