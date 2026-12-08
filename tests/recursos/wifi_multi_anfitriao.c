// SPDX-License-Identifier: GPL-2.0-or-later
/* wifi_multi_anfitriao.c - D604: las decisiones de varios adaptadores Wi-Fi y de la ruta por defecto
 * (kernel/rede/wifi_multi_logica.h y kernel/rede/rota_logica.h), en el anfitrión con ASan/UBSan.
 * Lo lanza tests/h604_multi_wifi.py. Imprime «ok ...» por comprobación y «FALLO ...» si alguna falla. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../../kernel/rede/wifi_multi_logica.h"
#include "../../kernel/rede/rota_logica.h"

static int oks, fallos;
#define CHECK(c, ...) do { if (c) { oks++; printf("ok "); } else { fallos++; printf("FALLO "); } \
                           printf(__VA_ARGS__); printf("\n"); } while (0)

/* Los huecos del kernel, simulados: aparecer y retirar como wifi_usb_reconhecer/wifi_usb_retirado. */
static wm_hueco_t h[4];
static int aparecer(unsigned char grupo)
{
    int k = wm_escolher(h, 4, grupo);
    if (k >= 0) { h[k].criado = h[k].usado = true; h[k].grupo = grupo; }
    return k;
}
static void retirar(int k) { h[k].usado = false; }

static void huecos(void)
{
    memset(h, 0, sizeof h);
    /* El Comfast CF-WU810N (RTL8188EU, 0bda:8179) solo: como antes, wlan0 (hueco 0). */
    CHECK(wusb_familia(0x0BDA, 0x8179) == WUSB_RTL8188EU, "0bda:8179 es el RTL8188EU (Comfast CF-WU810N)");
    CHECK(wm_grupo_usb(WUSB_RTL8188EU) == WM_GRUPO_R88E && wm_grupo_usb(WUSB_RTL8192CU) == WM_GRUPO_R88E,
          "RTL8188EU y RTL8192CU comparten driver (rtl8188eu.c)");
    int c = aparecer(WM_GRUPO_R88E);
    CHECK(c == 0, "el Comfast solo va en el hueco 0 (wlan0), como antes de la D604");
    /* Con un segundo adaptador (la Intel interna, simulada): el Comfast sigue en wlan0, la Intel en wlan1. */
    int i = aparecer(WM_GRUPO_PCI);
    CHECK(i == 1 && h[0].usado && h[0].grupo == WM_GRUPO_R88E, "Comfast + Intel: el Comfast no se mueve (wlan0), la Intel wlan1");
    CHECK(aparecer(WM_GRUPO_R88E) == WM_YA_HAY, "un segundo pincho del mismo driver no se usa (búferes estáticos del driver)");
    CHECK(aparecer(WM_GRUPO_PCI) == WM_YA_HAY, "una segunda tarjeta PCIe tampoco");
    /* El Comfast se desenchufa y se vuelve a enchufar: recupera su hueco (y su tarea). */
    retirar(c);
    int a = aparecer(WM_GRUPO_AIC);
    CHECK(a == 2, "un AIC8800 con el Comfast fuera va a un hueco sin estrenar, no al del Comfast");
    CHECK(aparecer(WM_GRUPO_R88E) == 0, "el Comfast al volver recupera wlan0");
    /* El AIC8800 tras cargar el firmware vuelve como otro PID: mismo hueco. */
    retirar(a);
    CHECK(aparecer(WM_GRUPO_AIC) == 2, "el AIC8800 que vuelve tras cargar el firmware conserva su hueco");
    CHECK(aparecer(WM_GRUPO_RT28) == 3, "un Ralink en el cuarto hueco");
    memset(h, 0, sizeof h);
    for (int k = 0; k < 4; k++) h[k].criado = h[k].usado = true, h[k].grupo = (unsigned char)(k + 1);
    h[3].grupo = WM_GRUPO_AIC; h[2].grupo = WM_GRUPO_RT28;
    CHECK(wm_escolher(h, 4, WM_GRUPO_NENHUM) == WM_LLENO, "un grupo desconocido no ocupa hueco");
    h[1].usado = false;
    CHECK(wm_escolher(h, 4, WM_GRUPO_PCI) == 1, "con todo estrenado, el primer hueco libre aunque fuera de otro driver");
    for (int k = 0; k < 4; k++) h[k].usado = true;
    h[0].grupo = WM_GRUPO_RT28; h[1].grupo = WM_GRUPO_RT28 + 0;   /* ninguno PCI */
    h[0].grupo = 9; h[1].grupo = 10; h[2].grupo = 11; h[3].grupo = 12;
    CHECK(wm_escolher(h, 4, WM_GRUPO_PCI) == WM_LLENO, "cuatro adaptadores: no cabe un quinto");
}

static void principal(void)
{
    wm_cand_t c[4];
    memset(c, 0, sizeof c);
    CHECK(wm_principal(c, 4) == -1, "sin adaptadores no hay principal");
    c[0] = (wm_cand_t){ true, true, false, 600 };
    CHECK(wm_principal(c, 4) == 0, "un solo adaptador (el Comfast) es el principal");
    c[1] = (wm_cand_t){ true, false, false, 600 };   /* la Intel sin «iwlwifi 3»: falló */
    CHECK(wm_principal(c, 4) == 0, "Comfast listo + Intel apagada: el Comfast");
    c[1] = (wm_cand_t){ true, true, false, 600 };
    CHECK(wm_principal(c, 4) == 0, "dos listos con la misma métrica: el hueco menor");
    c[1].metrica = 500;
    CHECK(wm_principal(c, 4) == 1, "dos listos: el de métrica menor");
    c[0].conectado = true;
    CHECK(wm_principal(c, 4) == 0, "el conectado manda sobre la métrica");
    c[1].conectado = true;
    CHECK(wm_principal(c, 4) == 1, "dos conectados: la métrica");
    CHECK(wm_indice_nome("wlan0") == 0 && wm_indice_nome("wlan3") == 3, "wlanN -> N");
    CHECK(wm_indice_nome("wlan") == -1 && wm_indice_nome("wlan10") == -1 && wm_indice_nome("eth0") == -1 &&
          wm_indice_nome((const char *)0) == -1 && wm_indice_nome("wlanx") == -1, "nombres que no son wlanN");
}

static void perfiles(void)
{
    const unsigned char comfast[6] = { 0x00, 0x13, 0xEF, 0x01, 0x02, 0x03 }, intel[6] = { 0x8C, 0x55, 0x4A, 9, 9, 9 };
    /* El Comfast solo, con el wifi.conf de antes (sin líneas «adaptador»): todo como antes. */
    CHECK(wm_perfil_serve(NULL, comfast, false, false, false, 1, false), "Comfast solo, WPA2 recordada: se conecta solo (como antes)");
    CHECK(wm_perfil_serve(NULL, comfast, true, false, false, 1, false), "Comfast solo, abierta recordada, wifi.conf de antes: también");
    /* Con un segundo adaptador. */
    CHECK(wm_perfil_serve(NULL, comfast, false, false, false, 2, false), "Comfast + Intel: la WPA2 recordada sigue valiendo para el Comfast");
    CHECK(!wm_perfil_serve(NULL, intel, false, false, false, 2, true), "...y la Intel no repite la misma red si el Comfast ya está en ella");
    CHECK(wm_perfil_serve(NULL, comfast, true, true, true, 2, false), "abierta: el Comfast, ya usado a mano (línea «adaptador»), sí");
    CHECK(!wm_perfil_serve(NULL, intel, true, false, true, 2, false), "abierta: un adaptador nuevo (la Intel) no se conecta solo");
    CHECK(!wm_perfil_serve(NULL, intel, true, false, false, 2, false), "abierta, wifi.conf de antes, dos adaptadores: ninguno nuevo se conecta solo");
    CHECK(!wm_perfil_serve(NULL, comfast, true, false, true, 1, false), "abierta: un pincho nuevo solo, con lista, tampoco");
    CHECK(wm_perfil_serve(comfast, comfast, true, false, true, 2, false), "red ligada al Comfast: con el Comfast, sí (aunque sea abierta)");
    CHECK(!wm_perfil_serve(comfast, intel, false, true, true, 2, false), "red ligada al Comfast: con la Intel, no");
    CHECK(wm_perfil_serve(intel, intel, false, false, true, 2, true), "red ligada: la regla de «otro en la misma red» no la para");
}

static void rotas(void)
{
    rota_cand_t r[3];
    memset(r, 0, sizeof r);
    CHECK(rota_padrao(r, 3) == -1, "sin candidatas, sin ruta por defecto");
    r[0] = (rota_cand_t){ true, true, 100 };   /* eth0 */
    r[2] = (rota_cand_t){ true, true, 600 };   /* wlan0 */
    CHECK(rota_padrao(r, 3) == 0, "cable (100) y Wi-Fi (600): el cable");
    r[0].usavel = false;
    CHECK(rota_padrao(r, 3) == 2, "el cable sin enlace: la Wi-Fi");
    r[0].usavel = true;
    CHECK(rota_padrao(r, 3) == 0, "el cable vuelve: vuelve la ruta");
    r[2].metrica = 50;
    CHECK(rota_padrao(r, 3) == 2, "métrica 50 en la Wi-Fi: la Wi-Fi");
    r[1] = (rota_cand_t){ true, true, 50 };
    CHECK(rota_padrao(r, 3) == 1, "dos con la misma métrica: el índice menor");
    r[0].usavel = r[1].usavel = r[2].usavel = false;
    CHECK(rota_padrao(r, 3) == 1, "ninguna con enlace: la de métrica menor igualmente (como con una tarjeta sin cable)");
    r[1].candidata = false;
    CHECK(rota_padrao(r, 3) == 2, "sin dirección no es candidata");
}

static void conf(void)
{
    const unsigned char m1[6] = { 0x00, 0x13, 0xEF, 0x01, 0x02, 0x03 }, m2[6] = { 0x52, 0x54, 0, 0x12, 0x34, 0x56 };
    const char *t = "# prioridad\nmetrica wlan1 300\nmetrica 00:13:ef:01:02:03 50\r\nmetrica eth0 70\nmetrica eth0 80\n"
                    "metrica eth1 10000\nmetrica eth2 abc\nmetrica eth3\nmetrica wlan1x 5\nbasura\n";
    unsigned int m = 0;
    CHECK(rc_metrica_de(t, (unsigned)strlen(t), "wlan1", m1, &m) && m == 50, "la línea por MAC gana a la del nombre (%u)", m);
    CHECK(rc_metrica_de(t, (unsigned)strlen(t), "wlan1", m2, &m) && m == 300, "sin MAC: por nombre (%u)", m);
    CHECK(rc_metrica_de(t, (unsigned)strlen(t), "eth0", m2, &m) && m == 80, "la última línea del nombre (%u)", m);
    CHECK(!rc_metrica_de(t, (unsigned)strlen(t), "eth1", m2, &m), "más de 9999 no vale");
    CHECK(!rc_metrica_de(t, (unsigned)strlen(t), "eth2", m2, &m) && !rc_metrica_de(t, (unsigned)strlen(t), "eth3", m2, &m),
          "líneas mal formadas: se ignoran");
    CHECK(!rc_metrica_de(t, (unsigned)strlen(t), "wlan", m2, &m), "el nombre entero, no un prefijo");
    CHECK(!rc_metrica_de("", 0, "eth0", m2, &m), "archivo vacío");
    /* Basura al azar: que no se salga de los límites (ASan). */
    srand(604);
    char b[300];
    for (int k = 0; k < 20000; k++) {
        int n = rand() % (int)sizeof b;
        for (int j = 0; j < n; j++) b[j] = "metrica wlan0 0123456789:abcdef\n #"[rand() % 34];
        char *c = malloc((size_t)n + 1);
        memcpy(c, b, (size_t)n);
        rc_metrica_de(c, (unsigned)n, "wlan0", m1, &m);
        free(c);
    }
    CHECK(1, "20000 rede.conf al azar sin salirse de los límites");
}

int main(void)
{
    huecos();
    principal();
    perfiles();
    rotas();
    conf();
    printf("%d ok, %d fallos\n", oks, fallos);
    if (!fallos) printf("wifi_multi ok\n");
    return fallos ? 1 : 0;
}
