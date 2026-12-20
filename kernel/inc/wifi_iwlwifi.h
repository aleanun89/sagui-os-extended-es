// SPDX-License-Identifier: GPL-2.0-or-later
/* wifi_iwlwifi.h - Intel iwlwifi (AX201 y AX210, D516): driver experimental, por fases.
 *   Fase A (esta): arrancar la tarjeta, cargar el firmware de Intel (context info + DMA), esperar ALIVE,
 *   INIT_COMPLETE y leer la NVM (MAC, bandas, cadenas) y la version del firmware; y apagarla otra vez.
 *   Sin interrupciones: todo por sondeo de CSR_INT y de la cola RX (CSR_INT_MASK queda a 0).
 * Solo se ejecuta si el mantenedor lo pide (linea «iwlwifi 1» en el fichero de ajustes del Wi-Fi), salvo las confirmadas
 * (iwl_confirmada: la 7265, D612), que se encienden solas. */
#ifndef SAGUI_WIFI_IWLWIFI_H
#define SAGUI_WIFI_IWLWIFI_H
#include "tipos.h"
#include "pci.h"
#include "../rede/wifi_iwlwifi_logica.h"

/* D516: 1 = al reconocer una Intel iwlwifi, mapear su BAR0 y leer la identificacion (escribe el
 * control de la tarjeta: PCI_OWN y MAC_ACCESS_REQ). EXPERIMENTAL: 0 por omision. */
#ifndef SAGUI_IWLWIFI_SONDA
#define SAGUI_IWLWIFI_SONDA 0
#endif

/* Lee la identificacion de la tarjeta dada. Devuelve 0 si la leyo; si no, -1 y *motivo dice por que.
 * Antes de tocar la BAR comprueba que la memoria del dispositivo este habilitada (no la cambia). */
int wifi_iwlwifi_sondar(const pci_disp_t *d, const char **motivo);

/* Lo que sabe el driver tras la fase A (para el registro, «wifi» y el informe). */
typedef struct {
    bool     achada, arrancou;   /* hay una Intel soportada en el PCI; la fase A termino bien */
    pci_disp_t pci;
    uint32_t hw_rev, rf_id;
    iwl_variante_t var;
    char     fw_versao[32];      /* «77.3cda2a2c.0» */
    iwl_alive_t alive;
    iwl_nvm_t nvm;
    uint8_t  mac[6];
    bool     rfkill;             /* el interruptor de la radio estaba en «apagado» */
    uint32_t ms_alive;           /* lo que tardo el ALIVE */
    const char *passo;           /* el ultimo paso intentado (para el diagnostico) */
} iwl_info_t;

/* Busca en el PCI una Intel iwlwifi (cualquiera de las del catalogo). true = hay una (y queda en info). */
bool iwl_procurar(void);
/* Fase A entera (mapear, arrancar, firmware, ALIVE, NVM, parar). 0 = bien; -1 = fallo (*motivo, y el paso
 * en iwl_info()->passo). Deja la tarjeta parada y sin DMA en los dos casos. Llamar desde una tarea. */
int iwl_fase_a(const char **motivo);
const iwl_info_t *iwl_info(void);
/* Fase B (EXPERIMENTAL): fase A sin parar y la preparación de iwx_init_hw; con com_busca = false es la fase A. */
int iwl_iniciar(bool com_busca, const char **motivo);
/* Búsqueda pasiva: cada trama 802.11 recibida (con su canal y su señal en dBm) va a «cb». Bloquea hasta 15 s. */
typedef void (*iwl_quadro_t)(const uint8_t *q, uint32_t n, int dbm, uint8_t canal);
int iwl_buscar(iwl_quadro_t cb, const char **motivo);
void iwl_atender(void);   /* sondear la cola mientras no se busca */
void iwl_parar(void);     /* reinicio, sin bus master, memoria liberada */
/* Fase C (EXPERIMENTAL): conectar. preparar antes de autenticarse; associado tras la respuesta de asociación; taxa
 * (TLC) después; enviar/receber tramas 802.11 enteras (el CCMP lo hace wifi.c); desassociar al irse. */
int  iwl_preparar(const uint8_t bssid[6], uint8_t canal, uint16_t intervalo, const char **motivo);
int  iwl_associado(uint16_t aid, uint16_t intervalo, bool pre_curto, bool slot_curto);
int  iwl_taxa(bool ht, uint8_t mcs);
void iwl_desassociar(void);
/* «iwlwifi detalle» en wifi-desempenho.conf: cada orden al firmware en el registro, con sus bytes y su respuesta. */
void iwl_registro_detalhado(bool sim);
int  iwl_enviar(const uint8_t *q, uint32_t n, bool gestao, bool eapol);
int  iwl_receber(iwl_quadro_t cb);
bool iwl_irq_ligar(void (*acordar)(void));   /* MSI para despertar a la tarea (2026-12-04); false = sigue el sondeo */
uint32_t iwl_irqs(void);
void iwl_contadores(uint32_t *ok, uint32_t *falhas, uint32_t *cheia);
/* D612 (2026-12-08): las Intel probadas en hardware real, que se encienden solas (fase C) sin «iwlwifi N» en los ajustes:
 * la 7265 (8086:095a/095b; probada en el HP 745 G3). «iwlwifi 0» las apaga. Las demás siguen siendo experimentales. */
bool iwl_confirmada(uint16_t modelo);
/* D516 (2026-12-20): las que se encienden solas, aunque sin MSI ni HT de serie: las confirmadas y la AX201 8086:a0f0
 * (probada en el Fujitsu U7411 sin pérdidas, con sondeo y sin HT). */
bool iwl_de_serie(uint16_t modelo);
/* D612: las tasas reales de la 7265 como índices de wifi_n.h (0xFF: no se saben; la AX201, siempre 0xFF): la del último
 * dato enviado bien (o por donde empieza la tabla), la del último recibido y si el enviado iba con GI corto. */
void iwl_taxas(uint8_t *tx, uint8_t *rx, bool *sgi);
void iwl_lq_permitir(bool sim);   /* D612: «iwlwifi_lq 0» la apaga (la tasa fija de la 7265) */
void iwl_contadores_rx(uint32_t *invalidas, uint32_t *cola_llena, uint32_t *sem_ouvinte);   /* D612 */
void iwl_antenas(uint8_t mascara);   /* «iwlwifi_ant N» (D516, U7411): solo esas antenas (1 A, 2 B, 3 las dos; 0 = las válidas) */
void iwl_diagnostico(char *s, uint32_t max);   /* D516 (U7411): STATISTICS del firmware, avisos y reintentos («ifconfig wlanN») */
#endif
