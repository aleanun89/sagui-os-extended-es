// SPDX-License-Identifier: GPL-2.0-or-later
/* ar5008.h - Wi-Fi integradas Atheros de la familia ath9k anterior al AR9003 (AR5008/AR9002, PCIe,
 * sin firmware), D511. EXPERIMENTAL: escrito para el AR9285 (168c:002b) del HP dv7 y sin probar
 * todavía en hardware. Misma interfaz que el AR9485 (ar9485.h): la usa la tarea «wifi»
 * (kernel/rede/wifi.c) cuando no hay AR9485. Sin interrupciones: la tarea sondea los anillos.
 * El driver (kernel/rede/ar5008.c) se escribió leyendo el athn(4) de OpenBSD (ISC); sus registros
 * y tablas están en kernel/terceros/bsd/athn/; la parte pura, en kernel/rede/ar5008_logica.h. */
#ifndef SAGUI_AR5008_H
#define SAGUI_AR5008_H
#include "tipos.h"
#include "ar9485.h"

/* Mismo estado y misma llamada de recepción que el AR9485 (la pila 802.11 no distingue). */
typedef ar9485_t ar5008_t;

/* Busca en el PCI una Atheros AR5008/AR9002 (sin tocar la tarjeta): true si hay una. */
bool ar5008_procurar(void);
/* Nombre del chip encontrado (por el identificador PCI hasta que se lee el SREV). */
const char *ar5008_nome(void);
int  ar5008_iniciar(const char **motivo);
void ar5008_parar(void);
const ar5008_t *ar5008_info(void);

void ar5008_canal(uint8_t canal);
void ar5008_modo_busca(bool busca);
int  ar5008_enviar(const uint8_t *q, uint32_t n, int tipo, bool cifrar_hw);
int  ar5008_receber(ar9485_rx_t chegou);
void ar5008_associado(const uint8_t bssid[6], uint16_t aid, bool slot_curto, bool preambulo_curto);
void ar5008_desassociado(void);
void ar5008_chave(int entrada, const uint8_t chave[16], const uint8_t *mac);
void ar5008_limpar_chaves(void);
void ar5008_periodico(void);
void ar5008_diagnostico(void);
void ar5008_cifra_hw(bool sim);

#endif
