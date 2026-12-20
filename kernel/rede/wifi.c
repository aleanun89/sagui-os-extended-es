/* wifi.c - Wi-Fi cliente (802.11 b/g) con el pincho Realtek RTL8188EU (D215).
 *
 * Una tarea del kernel, «wifi», hace todo lo que habla con el pincho (cada
 * acceso es una transferencia USB que duerme); la pila IP, que corre con las
 * interrupciones desactivadas y no puede dormir, solo ve dos colas en
 * memoria: lo que hay que mandar y lo que llegó (como un anillo de una
 * tarjeta PCI). Lo que hace la tarea:
 *   1. cambio de modo: el pincho puede aparecer como CD virtual (1111:1111,
 *      con el driver de Windows); se le manda la orden de expulsión SCSI de
 *      usb_modeswitch (StandardEject) y vuelve como 0bda:8179;
 *   2. eFuse (MAC), firmware de /lib/firmware y tablas del chip (rtl8188eu.c);
 *   3. búsqueda: por los canales 1 a 13, sondeo activo y balizas;
 *   4. conexión: autenticación abierta (o de clave compartida con WEP, o SAE
 *      con WPA3), asociación y el saludo de cuatro pasos (kernel/lib/wpa.c)
 *      con las claves CCMP en la CAM del chip (cifrado por hardware) y la
 *      renovación de la GTK;
 *   5. datos: Ethernet <-> 802.11 (LLC/SNAP) para la pila IP, como wlan0;
 *   6. pérdida de balizas, reconexión y redes recordadas (/home/.config/wifi.conf,
 *      que escribe el programa «wifi»: el SSID y la PMK, nunca la contraseña).
 *
 * D220 (v7.3.2): WEP (40 y 104 bits, abierta y de clave compartida), WPA y
 * WPA/WPA2 mixto con TKIP, y WPA3-Personal (SAE, kernel/lib/sae.c) con la
 * 802.11w. Por hardware solo va el CCMP de las tramas de datos (como el urtwn
 * de OpenBSD): TKIP y WEP se cifran y descifran aquí (kernel/lib/wpa_cifra.c),
 * igual que el CCMP de las tramas de gestión protegidas y el BIP.
 *
 * D238 (v7.4.2): rendimiento. La recepción con una cola de lecturas USB en
 * vuelo (la IRQ del xHCI despierta a la tarea), el envío sin esperar a cada
 * trama (xHCI), la 802.11n (HT, MCS 0-7 a 20 MHz, GI corto) cuando la red la
 * tiene, con WMM y CCMP, y los acuerdos de Block Ack rechazados (no hay búfer de
 * reordenación). Cada cosa vuelve sola a lo de antes si falla, y se puede
 * apagar en /home/.config/wifi-desempenho.conf («ht 0», «filas 0»).
 *
 * D280 (v8.2): el mismo programa y la misma pila 802.11 sirven también a la
 * Wi-Fi integrada Atheros AR9485 (PCIe 168c:0032, kernel/rede/ar9485.c): sin
 * firmware ni eFuse, el chip se enciende desde la propia tarea y los anillos DMA
 * se sondean. Las llamadas al chip pasan por las funciones «drv_*», que van al
 * RTL8188EU o al AR9485 según cuál esté (por ahora solo uno a la vez). El AR9485
 * se asocia como b/g (sin HT) y su CCMP va por software (ar9485.c lo explica).
 *
 * D499 (v8.5.7, EXPERIMENTAL): el Aicsemi AIC8800D80 (kernel/rede/aic8800.c) es FullMAC: el firmware
 * busca, se autentica y se asocia (SCANU_START, SM_CONNECT); aquí quedan la lista de redes (con las
 * mismas balizas, que llegan en SCANU_RESULT_IND), el saludo de WPA/WPA2 (el EAPOL va como datos), las
 * claves (MM_KEY_ADD) y el puerto controlado. Las tramas van y vienen como Ethernet. Sin WEP ni WPA3
 * todavía (el SAE lo pediría el firmware con SM_EXTERNAL_AUTH_REQUIRED_IND).
 *
 * No se admiten: Enterprise, A-MPDU, 40 MHz, ahorro de energía ni 5 GHz (el
 * RTL8188EU no lo tiene; el AR9485 es de 2,4 GHz). */
#include "wifi.h"
#include "acoes.h"
#include "ar9485.h"
#include "ar5008.h"
#include "wifi_pcie.h"
#include "wifi_iwlwifi.h"   /* D516: Intel AX201/AX210, fase A */
#include "wpa.h"
#include "wpa_cifra.h"
#include "sae.h"
#include "abi.h"
#include "aleatorio.h"
#include "console.h"
#include "cpu.h"
#include "memoria.h"
#include "permisos.h"
#include "processo.h"
#include "rede.h"
#include "relogio.h"
#include "sistema.h"
#include "texto.h"
#include "vfs.h"
#include "montagem.h"
#include "conf_sistema.h"
#include "aic8800_logica.h"   /* D499: los mensajes del AIC8800 (los resultados, la conexión) */
#include "trava.h"
#include "wifi_multi_logica.h"   /* D604: varios adaptadores */

#define DIR_FIRMWARE "/lib/firmware/"   /* D409: el archivo lo dice la familia del pincho (r88e_nome_firmware) */
#define CONFIG   "/home/.config/wifi.conf"
#define AJUSTES  "/home/.config/wifi-desempenho.conf"   /* D238: «ht 0» y «filas 0» apagan lo nuevo */

#define MAX_REDES  32
#define FILA       32
#define FILA_RX    64                  /* D238: una transferencia agregada trae varias tramas de golpe */

/* ------------------------------------------------------------ estado */

/* D604: hasta WIFI_MAX_AD adaptadores a la vez (la Intel interna y un pincho USB, por ejemplo), cada
 * uno con su estado, su lista de redes, su conexión (claves y contadores de repetición propios), sus
 * colas con la pila IP, su interfaz (wlan0, wlan1...) y su propia tarea «wifi», de modo que uno lento
 * (la carga del firmware, una búsqueda, la espera de la raíz) no frena a los demás.
 *
 * Todo lo que antes era una variable global de este archivo es ahora un campo de wifi_ad_t, y cada
 * función que lo usa empieza con «W = wa_atual()»: el adaptador de la tarea que corre (cada tarea
 * lleva el suyo). Lo que no corre en una tarea «wifi» (la llamada al sistema, la pila IP, el USB al
 * enumerar) elige el adaptador explícitamente. Los drivers siguen siendo de una tarjeta cada uno
 * (sus funciones no llevan contexto o tienen búferes estáticos): solo un adaptador por driver
 * (wm_grupo), y un segundo del mismo driver se anota y no se usa. */
#define WIFI_MAX_AD WIFI_MAX_ADAPTADORES   /* abi.h */
static const char canal_tarefa = 0;   /* todas las tareas «wifi» duermen aquí (la IRQ del xHCI despierta a todas) */

typedef struct {
    uint8_t   bssid[6];
    wpa_bss_t i;
    int8_t    rssi;
    uint16_t  intervalo, capacidade;
    uint8_t   canal_rx;      /* canal en el que se oyó */
    uint32_t  visto;
    wn_ap_t   n;             /* D238: HT y WMM de la baliza */
} bss_t;

/* D220: cómo es la conexión en curso. */
#define MODO_ABERTA 0
#define MODO_WEP    1
#define MODO_WPA    2                  /* saludo de cuatro pasos (WPA, WPA2, PSK-SHA256) */
#define MODO_SAE    3                  /* SAE y luego el saludo (WPA3) */

/* Colas con la pila IP (como el anillo de una tarjeta PCI). */
typedef struct { uint16_t n; uint8_t q[ETH_MAX]; } quadro_eth_t;

typedef struct wifi_ad {
    int        idx;                    /* el hueco: la interfaz es wlan<idx> */
    bool       usado;                  /* hay (o se espera) un adaptador en el hueco */
    uint8_t    grupo;                  /* WM_GRUPO_*: el driver que lo lleva */
    processo_t *tarefa;                /* su tarea «wifi» (NULL = todavía sin crear) */
    bool       tarefa_criada;

    r88e_t     chip;
    usb_disp_t *disp_novo;             /* lo apuntó usb.c: la tarea lo arranca */
    bool       via_pci;                /* D280: el chip es una tarjeta PCIe, no un pincho USB */
    bool       pci_5008;               /* D511: la tarjeta PCIe es una Atheros AR5008/AR9002 (ar5008.c), no el AR9485 */
    bool       pci_novo;               /* la tarjeta PCI está por encender: la tarea la arranca */
    bool       ajuste_cifra_hw;        /* «cifrado hw» en wifi-desempenho.conf: CCMP del AR9485 por hardware */
    int        ajuste_iwlwifi;         /* D516: «iwlwifi 1» (fase A), «iwlwifi 2» (B: buscar), «iwlwifi 3» (C: conectar) */
    bool       pci_iwl;                /* D516: la tarjeta PCIe es una Intel iwlwifi (wifi_iwlwifi.c) */

    uint32_t   estado;
    char       erro[80];
    char       nome_chip[48];

    bss_t      redes[MAX_REDES];
    int        nredes;
    bool       buscando, pedido_busca;
    uint32_t   buscas;

    pedido_wifi_t pedido;              /* la conexión pedida (o la recordada) */
    bool       pedido_conectar, pedido_desconectar, auto_conectar;
    bss_t      alvo;                   /* la red a la que estamos conectados (o conectando) */
    uint16_t   aid;
    bool       chaves_ok;
    wpa_sup_t  sup;
    uint64_t   pn_tx;                  /* contador del CCMP o TSC del TKIP de lo que mandamos */
    uint64_t   pn_rx_par[17], pn_rx_grupo;   /* contra la repetición (por TID; 16 = sin QoS) */
    uint32_t   ultima_baliza, conectado_em, saudacao_desde;
    int        sinal;
    uint32_t   ind_ignoradas;          /* D515: avisos periódicos del firmware (AIC8800) que no aportan */
    uint32_t   rx_quadros, tx_quadros, balizas, respostas_sondeo, swdec;

    int        modo;
    wpa_par_t  par;                    /* lo negociado (cifrados, AKM, 802.11w) */
    sae_t      sae;
    uint32_t   iv_wep;
    uint8_t    chave_wep[13], nchave_wep;
    uint64_t   pn_rx_gestao, ipn_rx;   /* 802.11w: gestión protegida (CCMP) y de grupo (BIP) */
    bool       saq_ativa;              /* consulta SA en curso (desautenticación sin proteger) */
    uint16_t   saq_id;
    uint32_t   saq_ate, saq_reenvio;
    bool       houve_falha_mic;        /* contramedidas de TKIP (12.8.2) */
    uint32_t   falha_mic_em, tkip_bloqueado_ate;
    uint32_t   gestao_hw;              /* tramas de gestión protegidas que el chip dice haber descifrado */

    /* D238: rendimiento. */
    bool       ajuste_ht, ajuste_filas;
    bool       usar_ht;                /* la asociación en curso anuncia HT y WMM */
    volatile bool resp_assoc_ht;       /* la respuesta de asociación trae HT Capabilities */
    uint8_t    ht_vetados[4][6];       /* puntos de acceso con los que la HT falló (hasta reiniciar) */
    int        n_vetados;
    uint32_t   rx_bytes, tx_bytes, addba_recusados;
    /* D612 (7265, 2026-12-07): dónde se pierde la bajada. Se cuenta en iwl_rx y entregar_eth, fuera del camino del
     * RTL8188EU (h604): datos de par del AP que llegan, MSDU que salen hacia la red, huecos de secuencia, reintentos. */
    uint32_t   rx_huecos, rx_reintentos, rx_dados_par, rx_msdu, rx_fila_cheia;
    bool       iwl_ht;                 /* D516: la Intel se asocia con HT (las confirmadas, o «iwlwifi_ht 1») */
    uint16_t   seq_rx[17];                                          /* último número de secuencia por TID */
    uint32_t   seq_rx_vista;                                        /* bit por TID: ya hay uno */
    uint32_t   marca_rx_bytes, marca_tx_bytes, marca_em;   /* para el registro periódico */
    /* Respuestas de gestión que espera la conexión. La autenticación guarda el
     * cuerpo entero (SAE y clave compartida lo necesitan). */
    volatile int resp_auth, resp_assoc;
    uint8_t    auth_corpo[600];
    uint32_t   nauth_corpo;
    uint16_t   auth_alg, auth_seq;

    quadro_eth_t *fila_tx, *fila_rx;   /* FILA y FILA_RX tramas (kmalloc: no ocupan en el hueco vacío) */
    uint32_t   tx_ini, tx_qtd, rx_ini, rx_qtd;
    placa_t    placa_wifi;

    r88e_rx_t  iwl_cb;                 /* D516 */
    volatile bool aic_busca_fim;       /* D499: llegó SCANU_START_CFM */
    uint32_t   aic_desconhecidas;

    /* Búferes de trabajo (antes estáticos dentro de cada función: ahora cada tarea tiene los suyos). */
    uint8_t    tq[2400];               /* la trama en montaje */
    uint8_t    eapol_eth[ETH_MAX], msdu_eth[ETH_MAX], tx_q[ETH_MAX];
    uint8_t    eapol_resp[WPA_EAPOL_MAX], mic_resp[WPA_EAPOL_MAX];
    uint8_t    cq[2400], rq[2400], gestao_q[2400];
    uint8_t    sae_corpo[2 + 255 + 32 + 64 + 3];
    uint8_t    sae_ficha[255];         /* anti-clogging token (12.4.6) */
    uint8_t    aic_ies[256];
    char       ruta_fw[96];
    bool       fw_faltou;              /* nota en D409: faltaba el firmware y se espera a que se monte la raíz */
    uint32_t   fw_geracao;             /* generación de montajes cuando faltó */
    /* D516 (U7411, 2026-12-20): la Intel quedó apagada porque el fichero de ajustes aún no se veía (raíz en un
     * pincho USB: /sistema/conf y /home se montan después); se vuelve a mirar hasta iwl_ajuste_ate. */
    bool       iwl_ajuste_espera;
    uint32_t   iwl_ajuste_ate, iwl_ajuste_prox;
} wifi_ad_t;

static wifi_ad_t *ads[WIFI_MAX_AD];    /* se crean al aparecer el adaptador y no se liberan nunca */
static wifi_ad_t wa_vazio;             /* fuera de una tarea «wifi»: nada que hacer (estado 0 = sin adaptador) */

/* El adaptador de la tarea que corre. */
static wifi_ad_t *wa_atual(void)
{
    processo_t *p = processo_atual();
    for (int i = 0; i < WIFI_MAX_AD; i++) if (ads[i] && ads[i]->tarefa == p) return ads[i];
    return &wa_vazio;
}

/* D604: los búferes estáticos de kernel/lib/wpa.c y wpa_cifra.c (el MIC del EAPOL, la GTK descifrada, el
 * BIP) y las tablas que la P-256 de sae.c calcula la primera vez son de todas las tareas: quien los usa
 * toma este cerrojo (reentrante, duerme si otra tarea lo tiene; nunca se toma con las interrupciones
 * apagadas). */
static trava_t trava_cripto;
#define CRIPTO(x) do { trava_pegar(&trava_cripto); x; trava_soltar(&trava_cripto); } while (0)

/* ---- fin del estado por adaptador ---- */

/* D511: la misma interfaz en los dos drivers PCIe; PCI(canal) llama a ar9485_canal o a ar5008_canal. */
#define PCI(f) (W->pci_5008 ? ar5008_##f : ar9485_##f)

/* ------------------------------------------------------------ el chip (D280)
 * Una sola capa entre la pila 802.11 y los dos drivers. «chip» guarda lo que los dos
 * comparten (MAC, canal, tasa); lo propio de cada uno está en rtl8188eu.c y ar9485.c. */

static void anotar_erro(const char *s);

static void chip_sincronizar(void)
{
    wifi_ad_t *const W = wa_atual();
    if (!W->via_pci) return;
    const ar9485_t *a = PCI(info)();
    memcpy(W->chip.mac, a->mac, 6);
    W->chip.canal = a->canal;
    W->chip.taxa = a->taxa;
    W->chip.erros_usb = 0;
}

/* D409: el pincho USB puede ser el RTL8188EU (probado), los RTL8188CU/8192CU (rtl8188eu.c con la familia C)
 * o los Ralink RT2870/RT3070/RT5370 (rt2870.c): los dos primeros comparten las funciones r88e_*. */
/* Macros: usan el W de la función que las llama (D604). */
#define via_rt() (!W->via_pci && W->chip.familia == WUSB_RT2870)
#define via_iwl() (W->via_pci && W->pci_iwl)   /* D516: la Intel; nada de PCI(...) (es del AR9485) */
#define via_aic() (!W->via_pci && W->chip.familia == WUSB_AIC8800)   /* D499: FullMAC */
static void aic_eth(const uint8_t *eth, uint32_t n, int rssi, bool eapol);
static void aic_ind(uint16_t id, const uint8_t *par_, uint16_t npar);

/* D516: la recepción de la Intel llega con canal y señal; la pila quiere (trama, señal, descifrada). */
/* D612: los datos de par del AP (a nosotros), para «wifi estado»: huecos en los números de secuencia (lo que no llegó:
 * el AP se rindió o se tiró antes de aquí) y tramas con el bit de reintento (el AP no vio nuestro ACK a la primera). */
static void contar_bajada(wifi_ad_t *W, const uint8_t *q, uint32_t n)
{
    if (n < 24 || (q[0] & 0x0c) != 0x08 || (q[0] & 0x40) || (q[1] & 0x03) != 0x02 || (q[4] & 1)) return;
    if (W->estado != WIFI_CONECTADO || memcmp(q + 10, W->alvo.bssid, 6) != 0 || memcmp(q + 4, W->chip.mac, 6) != 0) return;
    int tid = (q[0] & 0x80) && n >= 26 ? (q[24] & 0x0F) : 16;
    uint16_t seq = (uint16_t)((q[22] | q[23] << 8) >> 4);
    W->rx_dados_par++;
    if (q[1] & 0x08) W->rx_reintentos++;
    if (W->seq_rx_vista & (1u << tid)) {
        uint16_t salto = (uint16_t)((seq - W->seq_rx[tid] - 1) & 0xFFFu);
        if (seq != W->seq_rx[tid] && salto < 256) W->rx_huecos += salto;   /* más: desorden o reinicio, no cuenta */
    }
    W->seq_rx[tid] = seq;
    W->seq_rx_vista |= 1u << tid;
}

/* D612: las tasas reales de la Intel (la 7265: la de la tabla con la que salen los datos y la de los que llegan) en el
 * chip, para «wifi estado» y el registro; si no se saben (la AX201), como estaban. */
static void iwl_taxas_chip(r88e_t *c)
{
    uint8_t tx, rx;
    bool sgi;
    iwl_taxas(&tx, &rx, &sgi);
    if (tx != 0xFF) { c->taxa = tx; c->sgi = sgi; }
    if (rx != 0xFF) c->taxa_rx = rx;
}

static void iwl_rx(const uint8_t *q, uint32_t n, int dbm, uint8_t canal)
{
    wifi_ad_t *const W = wa_atual();
    (void)canal;
    contar_bajada(W, q, n);
    iwl_taxas_chip(&W->chip);
    if (W->iwl_cb) W->iwl_cb(q, n, dbm, false);
}

static int drv_enviar(r88e_t *c, const uint8_t *q, uint32_t n, int tipo, bool cifrar)
{
    wifi_ad_t *const W = wa_atual();
    if (via_iwl()) return iwl_enviar(q, n, tipo == R88E_TX_GESTAO, tipo == R88E_TX_EAPOL);   /* D516 fase C (CCMP por software) */
    if (via_rt()) return rt28_enviar(c, q, n, tipo, cifrar);
    if (!W->via_pci) return r88e_enviar(c, q, n, tipo, cifrar);
    int r = PCI(enviar)(q, n, tipo == R88E_TX_GESTAO ? AR9485_TX_GESTAO : tipo == R88E_TX_EAPOL ? AR9485_TX_EAPOL : AR9485_TX_DADOS,
                          cifrar);
    W->chip.taxa = PCI(info)()->taxa;
    return r;
}

static int drv_receber(r88e_t *c, r88e_rx_t cb)
{
    wifi_ad_t *const W = wa_atual();
    if (via_aic()) return aic8800_receber(c, aic_eth, aic_ind);
    if (via_iwl()) { W->iwl_cb = cb; return iwl_receber(iwl_rx); }   /* D516 fase C: tramas 802.11 enteras, sin descifrar */
    if (via_rt()) return rt28_receber(c, cb);
    if (!W->via_pci) return r88e_receber(c, cb);
    int r = PCI(receber)(cb);
    PCI(periodico)();
    chip_sincronizar();
    return r;
}

static void drv_canal(r88e_t *c, uint8_t canal)
{
    wifi_ad_t *const W = wa_atual();
    if (via_aic() || via_iwl()) { c->canal = canal; return; }   /* el firmware elige el canal */
    if (via_rt()) { rt28_canal(c, canal); return; }
    if (!W->via_pci) { r88e_canal(c, canal); return; }
    PCI(canal)(canal);
    chip_sincronizar();
    if (!PCI(info)()->pronto && W->estado != WIFI_FALHOU) {   /* el reinicio falló: el registro dice por qué */
        W->estado = WIFI_FALHOU;
        anotar_erro("el chip dejó de responder al cambiar de canal (ver el registro [AR9485])");
    }
}

static void drv_modo_busca(r88e_t *c, bool b)
{
    wifi_ad_t *const W = wa_atual();
    if (via_aic() || via_iwl()) return;
    if (W->via_pci) PCI(modo_busca)(b);
    else if (via_rt()) rt28_modo_busca(c, b);
    else r88e_modo_busca(c, b);
}
static void drv_desassociado(r88e_t *c)
{
    wifi_ad_t *const W = wa_atual();
    if (via_aic()) { aic8800_desconectar(c); return; }
    if (via_iwl()) { iwl_desassociar(); return; }
    if (W->via_pci) PCI(desassociado)();
    else if (via_rt()) rt28_desassociado(c);
    else r88e_desassociado(c);
}
static void drv_associado(r88e_t *c, const uint8_t b[6], uint16_t intervalo, bool slot_curto, bool preambulo_curto)
{
    wifi_ad_t *const W = wa_atual();
    if (via_aic()) return;
    if (via_rt()) rt28_associado(c, b, intervalo, slot_curto, preambulo_curto);
    else r88e_associado(c, b, intervalo, slot_curto, preambulo_curto);
}
static void drv_limpar_chaves(r88e_t *c)
{
    wifi_ad_t *const W = wa_atual();
    if (via_aic() || via_iwl()) return;   /* las claves se van con la desconexión (SM_DISCONNECT) */
    if (W->via_pci) PCI(limpar_chaves)();
    else if (via_rt()) rt28_limpar_chaves(c);
    else r88e_limpar_chaves(c);
}
static void drv_rx_simples(r88e_t *c) { wifi_ad_t *const W = wa_atual(); if (!W->via_pci && !via_rt() && !via_aic()) r88e_rx_simples(c); }
static void drv_em_voo(r88e_t *c, uint32_t *rx, uint32_t *tx)
{
    wifi_ad_t *const W = wa_atual();
    if (W->via_pci || via_rt() || via_aic()) *rx = *tx = 0;
    else r88e_em_voo(c, rx, tx);
}
static void drv_chave(r88e_t *c, int entrada, const uint8_t k[16], const uint8_t *mac, uint8_t keyid)
{
    wifi_ad_t *const W = wa_atual();
    if (via_aic() || via_iwl()) return;   /* D499: instalar_chaves lo hace con MM_KEY_ADD */
    if (W->via_pci) PCI(chave)(entrada, k, mac);
    else if (via_rt()) rt28_chave(c, entrada, k, mac, keyid);
    else r88e_chave(c, entrada, k, mac, keyid);
}
static void drv_ht(r88e_t *c, bool ht, bool sgi, uint8_t mcs)
{
    wifi_ad_t *const W = wa_atual();
    if (via_iwl()) { c->ht = ht; c->sgi = sgi; iwl_taxa(ht, mcs); iwl_taxas_chip(c); return; }   /* D516; D612: la tasa real */
    if (via_aic()) { c->ht = ht; c->sgi = sgi; return; }   /* la tasa la lleva el firmware */
    if (W->via_pci) { c->ht = false; c->sgi = false; c->taxa = PCI(info)()->taxa; }
    else if (via_rt()) rt28_ht(c, ht, sgi, mcs);
    else r88e_ht(c, ht, sgi, mcs);
}
/* El CCMP de los datos lo hace el chip (RTL8188EU siempre; AR9485 solo si se pide). */
#define ccmp_por_hw() (via_rt() || via_iwl() ? false : (!W->via_pci || PCI(info)()->cifra_hw))   /* D409: los RT, todo por software */

/* La pila IP llama a esto (con las interrupciones apagadas, desde la tarea «rede» o una llamada al
 * sistema): el adaptador va explícito. Las funciones de placa_t no llevan contexto (D445), así que cada
 * hueco tiene las suyas (WL_HUECO, abajo). */
static bool wl_enviar_de(wifi_ad_t *W, const void *q, uint32_t n)
{
    if (!W || W->estado != WIFI_CONECTADO || !W->fila_tx || n < 14 || n > ETH_MAX) return false;
    bool i0 = int_salva_desliga();
    bool ok = W->tx_qtd < FILA;
    if (ok) {
        quadro_eth_t *f = &W->fila_tx[(W->tx_ini + W->tx_qtd) % FILA];
        memcpy(f->q, q, n);
        f->n = (uint16_t)n;
        W->tx_qtd++;
        acordar(&canal_tarefa);
    }
    int_restaura(i0);
    return ok;
}

static int wl_receber_de(wifi_ad_t *W, void *destino)
{
    if (!W || !W->fila_rx) return 0;
    bool i0 = int_salva_desliga();
    int n = 0;
    if (W->rx_qtd) {
        quadro_eth_t *f = &W->fila_rx[W->rx_ini];
        memcpy(destino, f->q, f->n);
        n = f->n;
        W->rx_ini = (W->rx_ini + 1) % FILA_RX;
        W->rx_qtd--;
    }
    int_restaura(i0);
    return n;
}

static bool wl_cabo_de(wifi_ad_t *W) { return W && W->estado == WIFI_CONECTADO; }
static bool wl_atender(void) { return false; }

#define WL_HUECO(k) \
    static bool wl_enviar##k(const void *q, uint32_t n) { return wl_enviar_de(ads[k], q, n); } \
    static int  wl_receber##k(void *d) { return wl_receber_de(ads[k], d); } \
    static bool wl_cabo##k(void) { return wl_cabo_de(ads[k]); }
WL_HUECO(0)
WL_HUECO(1)
WL_HUECO(2)
WL_HUECO(3)
_Static_assert(WIFI_MAX_AD == 4, "WL_HUECO: una línea por hueco");
static bool (*const wl_enviar_h[WIFI_MAX_AD])(const void *, uint32_t) = { wl_enviar0, wl_enviar1, wl_enviar2, wl_enviar3 };
static int  (*const wl_receber_h[WIFI_MAX_AD])(void *) = { wl_receber0, wl_receber1, wl_receber2, wl_receber3 };
static bool (*const wl_cabo_h[WIFI_MAX_AD])(void) = { wl_cabo0, wl_cabo1, wl_cabo2, wl_cabo3 };

static void entregar_eth(const uint8_t *q, uint32_t n)
{
    wifi_ad_t *const W = wa_atual();
    if (!W->fila_rx) return;
    bool i0 = int_salva_desliga();
    W->rx_msdu++;
    if (W->rx_qtd < FILA_RX) {
        quadro_eth_t *f = &W->fila_rx[(W->rx_ini + W->rx_qtd) % FILA_RX];
        memcpy(f->q, q, n);
        f->n = (uint16_t)n;
        W->rx_qtd++;
        W->rx_bytes += n;
    } else W->rx_fila_cheia++;                              /* D612: la cola hacia la red, llena: se pierde */
    int_restaura(i0);
    rede_acordar();   /* D238: la pila lo procesa ya, no en su próximo tic */
}

/* ------------------------------------------------------------ utilidades */

static uint32_t agora(void) { return relogio_tiques(); }
static bool passou(uint32_t t) { return (int32_t)(agora() - t) >= 0; }

static void dormir_tiques(uint32_t t)
{
    processo_atual()->acordar_em = agora() + (t ? t : 1);
    bool i0 = int_salva_desliga();
    bloquear(&canal_tarefa);
    ceder();
    int_restaura(i0);
}

static void anotar_erro(const char *s)
{
    wifi_ad_t *const W = wa_atual();
    txt_copia_n(W->erro, s, sizeof W->erro);
    klog("[WIFI] %s\n", s);
}

static int qualidade(int dbm)
{
    if (dbm <= -95) return 0;
    if (dbm >= -45) return 100;
    return (dbm + 95) * 2;
}

/* Las MAC ajenas no van al registro tal cual (D215): solo los tres últimos bytes. */
static void ofuscar(char *s, int max, const uint8_t *m)
{
    snformatar(s, (size_t)max, "xx:xx:xx:%02x:%02x:%02x", m[3], m[4], m[5]);
}

/* ------------------------------------------------------------ tramas de gestión */


static uint32_t cab_gestao(uint8_t subtipo, const uint8_t *destino, const uint8_t *bssid)
{
    wifi_ad_t *const W = wa_atual();
    memset(W->tq, 0, 24);
    W->tq[0] = (uint8_t)(subtipo << 4);
    memcpy(W->tq + 4, destino, 6);
    memcpy(W->tq + 10, W->chip.mac, 6);
    memcpy(W->tq + 16, bssid, 6);
    return 24;
}

static uint32_t ies_taxas(uint32_t k)
{
    wifi_ad_t *const W = wa_atual();
    static const uint8_t t[] = { 1, 8, 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24,
                                 50, 4, 0x30, 0x48, 0x60, 0x6c };
    memcpy(W->tq + k, t, sizeof t);
    return k + sizeof t;
}

static void enviar_sondeo(const uint8_t *ssid, uint8_t nssid)
{
    wifi_ad_t *const W = wa_atual();
    static const uint8_t todos[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    uint32_t k = cab_gestao(4, todos, todos);
    W->tq[k++] = 0;
    W->tq[k++] = nssid;
    memcpy(W->tq + k, ssid, nssid);
    k += nssid;
    k = ies_taxas(k);
    W->tq[k++] = 3; W->tq[k++] = 1; W->tq[k++] = W->chip.canal;
    if (drv_enviar(&W->chip, W->tq, k, R88E_TX_GESTAO, false) == 0) W->tx_quadros++;
}

/* Autenticación: algoritmo (0 abierta, 1 clave compartida, 3 SAE), paso y
 * estado, y el resto del cuerpo (lo de SAE o el reto de la clave compartida). */
static void enviar_auth(uint16_t alg, uint16_t seq, uint16_t st, const uint8_t *resto, uint32_t nresto)
{
    wifi_ad_t *const W = wa_atual();
    uint32_t k = cab_gestao(11, W->alvo.bssid, W->alvo.bssid);
    W->tq[k++] = (uint8_t)alg; W->tq[k++] = (uint8_t)(alg >> 8);
    W->tq[k++] = (uint8_t)seq; W->tq[k++] = (uint8_t)(seq >> 8);
    W->tq[k++] = (uint8_t)st; W->tq[k++] = (uint8_t)(st >> 8);
    if (nresto) { memcpy(W->tq + k, resto, nresto); k += nresto; }
    if (drv_enviar(&W->chip, W->tq, k, R88E_TX_GESTAO, false) == 0) W->tx_quadros++;
}

static void enviar_assoc(void)
{
    wifi_ad_t *const W = wa_atual();
    uint32_t k = cab_gestao(0, W->alvo.bssid, W->alvo.bssid);
    uint16_t cap = 0x0001;                         /* ESS */
    if (W->alvo.capacidade & 0x0020) cap |= 0x0020;   /* preámbulo corto */
    if (W->alvo.capacidade & 0x0400) cap |= 0x0400;   /* ranura corta */
    if (W->modo != MODO_ABERTA) cap |= 0x0010;        /* privacidad */
    W->tq[k++] = (uint8_t)cap; W->tq[k++] = (uint8_t)(cap >> 8);
    W->tq[k++] = 10; W->tq[k++] = 0;                     /* intervalo de escucha */
    W->tq[k++] = 0;
    W->tq[k++] = W->alvo.i.nssid;
    memcpy(W->tq + k, W->alvo.i.ssid, W->alvo.i.nssid);
    k += W->alvo.i.nssid;
    k = ies_taxas(k);
    if (W->modo >= MODO_WPA) k += wpa_montar_ie(&W->par, W->tq + k);   /* RSN (o WPA) y, con H2E, el RSNXE */
    if (W->usar_ht) {
        /* D238: 802.11n. Las HT Capabilities y el WMM (una estación HT es de QoS:
         * sin WMM, hostapd y la mayoría de los routers la asocian como b/g). */
        k += wn_ie_ht_cap(W->tq + k);
        k += wn_ie_wmm(W->tq + k);
    }
    if (drv_enviar(&W->chip, W->tq, k, R88E_TX_GESTAO, false) == 0) W->tx_quadros++;
}

/* Con la 802.11w activa, las tramas de gestión de unidifusión (desautenticación,
 * desasociación, acción) van protegidas con CCMP y la clave de par (IEEE 802.11-2020, 12.2.8):
 * se cifran aquí, el chip las manda tal cual. */
static bool pmf_ativa(void) { wifi_ad_t *const W = wa_atual(); return W->chaves_ok && W->par.pmf && W->modo >= MODO_WPA; }

static void enviar_gestao(uint32_t k)
{
    wifi_ad_t *const W = wa_atual();
    if (pmf_ativa()) k = ccmp_cifrar(W->tq, 24, k, W->sup.ptk + 32, ++W->pn_tx, 0);
    if (drv_enviar(&W->chip, W->tq, k, R88E_TX_GESTAO, false) == 0) W->tx_quadros++;
}

static void enviar_deauth(uint16_t motivo)
{
    wifi_ad_t *const W = wa_atual();
    uint32_t k = cab_gestao(12, W->alvo.bssid, W->alvo.bssid);
    W->tq[k++] = (uint8_t)motivo; W->tq[k++] = (uint8_t)(motivo >> 8);
    enviar_gestao(k);
}

/* Consulta SA (802.11w, 11.13): acción de la categoría 8. */
static void enviar_sa_query(uint8_t acao, uint16_t id)
{
    wifi_ad_t *const W = wa_atual();
    uint32_t k = cab_gestao(13, W->alvo.bssid, W->alvo.bssid);
    W->tq[k++] = 8;
    W->tq[k++] = acao;                                /* 0 = petición, 1 = respuesta */
    W->tq[k++] = (uint8_t)id; W->tq[k++] = (uint8_t)(id >> 8);
    enviar_gestao(k);
}

/* ------------------------------------------------------------ 802.11n (D238) */

static bool ht_vetado(const uint8_t *bssid)
{
    wifi_ad_t *const W = wa_atual();
    for (int i = 0; i < W->n_vetados; i++) if (!memcmp(W->ht_vetados[i], bssid, 6)) return true;
    return false;
}

static void ht_vetar(const uint8_t *bssid, const char *motivo)
{
    wifi_ad_t *const W = wa_atual();
    if (ht_vetado(bssid)) return;
    memcpy(W->ht_vetados[W->n_vetados < 4 ? W->n_vetados++ : 3], bssid, 6);
    klog("[WIFI] 802.11n: %s; con esta red, b/g hasta reiniciar\n", motivo);
}

/* La HT solo con CCMP o sin cifrado: la 802.11n prohíbe las tasas HT con TKIP
 * y WEP (IEEE 802.11-2020, 12.5.2.1 y 12.5.3.1) y hostapd rechaza la asociación
 * HT de una estación TKIP. */
static bool ht_possivel(const bss_t *b)
{
    wifi_ad_t *const W = wa_atual();
    if (W->via_pci && !(via_iwl() && W->iwl_ht)) return false;   /* D280: el AR9485 se asocia como b/g */
    /* D516: la Intel sí (2026-12-04): la tasa la elige el firmware (TLC con los MCS del AP, 20 MHz); los Block Ack se
     * rechazan como con el RTL8188EU; si el saludo no termina con HT, wifi.c lo veta y repite como b/g (D238).
     * Solo las confirmadas en hardware (la 7265, medida en HT20) o con «iwlwifi_ht 1»: la AX201 no se ha probado con HT. */
    if (via_rt()) return false;                             /* D409: los Ralink también (tasas fijas, sin HT) */
    if (!W->ajuste_ht || !b->n.ht || !b->n.wmm || ht_vetado(b->bssid)) return false;
    if (W->modo == MODO_ABERTA) return true;
    return W->modo >= MODO_WPA && W->par.cifra_par == WPA_CIFRA_CCMP;
}

/* Lo lee la tarea antes de arrancar el chip y de cada conexión: «ht 0» y
 * «filas 0» (una por línea) apagan la 802.11n y las colas USB. Sin el archivo,
 * todo encendido. */
static void ler_ajustes(void)
{
    wifi_ad_t *const W = wa_atual();
    uint8_t *txt;
    uint32_t tam;
    W->ajuste_ht = W->ajuste_filas = true;
    W->ajuste_cifra_hw = false;
    W->ajuste_iwlwifi = 0;
    const char *arq = conf_sistema_separada() ? "/etc/wifi-desempenho.conf" : AJUSTES;   /* D371: de la máquina */
    if (!vfs_existe_arquivo(arq) || vfs_ler_inteiro(arq, &txt, &tam) < 0) return;
    for (uint32_t i = 0; i < tam;) {
        uint32_t f = i;
        while (f < tam && txt[f] != '\n') f++;
        const char *l = (const char *)txt + i;
        uint32_t nl = f - i;
        while (nl && (l[nl - 1] == '\r' || l[nl - 1] == ' ')) nl--;
        if (nl == 4 && !memcmp(l, "ht 0", 4)) W->ajuste_ht = false;
        else if (nl == 7 && !memcmp(l, "filas 0", 7)) W->ajuste_filas = false;
        else if (nl == 10 && !memcmp(l, "cifrado hw", 10)) W->ajuste_cifra_hw = true;   /* D280: CCMP del AR9485 por hardware */
        else if (nl == 9 && !memcmp(l, "iwlwifi ", 8) && (l[8] >= '1' && l[8] <= '3')) W->ajuste_iwlwifi = l[8] - '0';   /* D516 */
        i = f + 1;
    }
    kfree(txt);
}

/* El punto de acceso pide un acuerdo de Block Ack para mandarnos A-MPDU: se
 * rechaza con el estado 37 (como hace Linux cuando no puede), repitiendo el
 * token y los parámetros, para que no se quede esperando ni reintentando.
 * Aceptarlo pediría un búfer de reordenación por TID antes de la comprobación
 * de repetición del CCMP (las MPDU reenviadas llegan desordenadas). */
static void recusar_addba(const uint8_t *b, uint32_t nb)
{
    wifi_ad_t *const W = wa_atual();
    uint8_t r[WN_ADDBA_RESP_TAM];
    if (W->estado < WIFI_CONECTANDO || W->estado > WIFI_CONECTADO) return;
    if (!wn_addba_resposta(b, nb, WN_ESTADO_RECUSADO, r)) return;
    uint32_t k = cab_gestao(13, W->alvo.bssid, W->alvo.bssid);
    memcpy(W->tq + k, r, sizeof r);
    k += sizeof r;
    enviar_gestao(k);
    if (W->addba_recusados++ == 0)
        klog("[WIFI] el punto de acceso pidió Block Ack (TID %u): se rechaza; sin A-MPDU\n", (unsigned)((b[3] >> 2) & 0x0F));
}

/* ------------------------------------------------------------ datos */

/* Ethernet (destino, origen, tipo, carga) -> 802.11 hacia el punto de acceso. */
static void enviar_dados(const uint8_t *eth, uint32_t n, bool eapol)
{
    wifi_ad_t *const W = wa_atual();
    if (n < 14 || n > ETH_MAX) return;
    if (via_aic()) {   /* D499: el firmware arma la 802.11 y cifra */
        (void)eapol;
        if (aic8800_enviar_eth(&W->chip, eth, n) == 0) W->tx_quadros++;
        return;
    }
    /* El CCMP lo hace el chip (el RTL8188EU siempre; el AR9485 solo con «cifrado hw»,
     * D280); si no, y TKIP y WEP, el software (D220). */
    uint8_t cifra = W->modo == MODO_WEP ? WPA_CIFRA_WEP40 : W->par.cifra_par;
    bool ccmp = W->chaves_ok && cifra == WPA_CIFRA_CCMP;
    bool cifrar = ccmp && ccmp_por_hw();
    bool ccmp_soft = ccmp && !cifrar;
    bool soft = W->chaves_ok && cifra != WPA_CIFRA_CCMP;
    memset(W->tq, 0, 24);
    W->tq[0] = 0x08;                       /* datos */
    W->tq[1] = (uint8_t)(0x01 | (cifrar ? 0x40 : 0));   /* hacia el sistema de distribución (ccmp_cifrar pone el bit de protegida) */
    memcpy(W->tq + 4, W->alvo.bssid, 6);
    memcpy(W->tq + 10, W->chip.mac, 6);
    memcpy(W->tq + 16, eth, 6);
    uint32_t k = 24;
    if (cifrar) {
        W->pn_tx++;
        W->tq[k++] = (uint8_t)W->pn_tx;
        W->tq[k++] = (uint8_t)(W->pn_tx >> 8);
        W->tq[k++] = 0;
        W->tq[k++] = 0x20;                 /* ExtIV, clave 0 (la de par) */
        for (int i = 2; i < 6; i++) W->tq[k++] = (uint8_t)(W->pn_tx >> (8 * i));
    }
    static const uint8_t llc[6] = { 0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00 };
    memcpy(W->tq + k, llc, 6);
    k += 6;
    memcpy(W->tq + k, eth + 12, n - 12);   /* tipo y carga */
    k += n - 12;
    if (ccmp_soft) k = ccmp_cifrar(W->tq, 24, k, W->sup.ptk + 32, ++W->pn_tx, 0);
    else if (soft && W->modo == MODO_WEP) k = wep_cifrar(W->tq, 24, k, W->chave_wep, W->nchave_wep, W->iv_wep++ & 0xFFFFFF, 0);
    else if (soft) k = tkip_cifrar(W->tq, 24, k, W->sup.ptk + 32, W->sup.ptk + 56, ++W->pn_tx, 0);   /* Michael de la estación */
    if (drv_enviar(&W->chip, W->tq, k, eapol ? R88E_TX_EAPOL : R88E_TX_DADOS, cifrar) == 0) W->tx_quadros++;
}

static void enviar_eapol(const uint8_t *e, uint32_t n)
{
    wifi_ad_t *const W = wa_atual();
    if (n + 14 > sizeof W->eapol_eth) return;
    memcpy(W->eapol_eth, W->alvo.bssid, 6);
    memcpy(W->eapol_eth + 6, W->chip.mac, 6);
    W->eapol_eth[12] = 0x88; W->eapol_eth[13] = 0x8E;
    memcpy(W->eapol_eth + 14, e, n);
    enviar_dados(W->eapol_eth, n + 14, true);
}

static void ficou_conectado(void);
static void desconectar(const char *motivo, bool avisar_ap);

/* Solo el CCMP va a la CAM del chip; las claves de TKIP se quedan en «sup» y
 * las usa el software (D220). La IGTK (802.11w) también es del software. */
static void instalar_chaves(bool de_par)
{
    wifi_ad_t *const W = wa_atual();
    if (via_aic()) {
        /* D499: CCMP o TKIP al firmware (TKIP: la TK y las dos claves de Michael, 32 bytes, como
         * las da wpa_supplicant), y luego se abre el puerto controlado. */
        bool tp = W->par.cifra_par == WPA_CIFRA_TKIP, tg = W->par.cifra_grupo == WPA_CIFRA_TKIP;
        if (de_par && aic8800_chave(&W->chip, true, 0, W->sup.ptk + 32, tp ? 32 : 16, tp) < 0)
            klog("[WIFI] AIC8800: no se pudo instalar la clave de par\n");
        if (W->sup.ngtk && aic8800_chave(&W->chip, false, W->sup.gtk_id, W->sup.gtk, W->sup.ngtk, tg) < 0)
            klog("[WIFI] AIC8800: no se pudo instalar la clave de grupo %u\n", W->sup.gtk_id);
        if (de_par && aic8800_porta(&W->chip, true) < 0) klog("[WIFI] AIC8800: no se pudo abrir el puerto controlado\n");
        return;
    }
    if (de_par && W->par.cifra_par == WPA_CIFRA_CCMP) drv_chave(&W->chip, 4, W->sup.ptk + 32, W->alvo.bssid, 0);
    if (W->sup.ngtk == 16 && W->par.cifra_grupo == WPA_CIFRA_CCMP)
        drv_chave(&W->chip, W->sup.gtk_id, W->sup.gtk, (const uint8_t *)0, W->sup.gtk_id);
    if (W->sup.ngtk) {
        W->pn_rx_grupo = (uint64_t)W->sup.rsc[0] | (uint64_t)W->sup.rsc[1] << 8 | (uint64_t)W->sup.rsc[2] << 16 |
                      (uint64_t)W->sup.rsc[3] << 24 | (uint64_t)W->sup.rsc[4] << 32 | (uint64_t)W->sup.rsc[5] << 40;
        if (W->pn_rx_grupo) W->pn_rx_grupo--;
    }
    if (W->sup.tem_igtk) {
        W->ipn_rx = 0;
        for (int i = 0; i < 6; i++) W->ipn_rx |= (uint64_t)W->sup.ipn[i] << (8 * i);
        if (W->ipn_rx) W->ipn_rx--;
    }
}

static void eapol_chegou(const uint8_t *e, uint32_t n)
{
    wifi_ad_t *const W = wa_atual();
    uint32_t nr = 0;
    if (W->modo < MODO_WPA) return;
    int r;
    CRIPTO(r = wpa_processar(&W->sup, e, n, W->eapol_resp, &nr));   /* D604: búferes estáticos de wpa.c */
    switch (r) {
    case WPA_RESPONDER:
        if (!W->saudacao_desde) W->saudacao_desde = agora();
        if (W->sup.tem_pmkid && W->sup.pmkid_visto && !W->sup.pmkid_ok)
            klog("[WIFI] el PMKID del mensaje 1 no es el del SAE (se sigue: el MIC dirá si la PMK es la misma)\n");
        enviar_eapol(W->eapol_resp, nr);
        break;
    case WPA_CHAVES:
        enviar_eapol(W->eapol_resp, nr);
        instalar_chaves(true);
        W->chaves_ok = true;
        if (W->par.pmf && !W->sup.tem_igtk) klog("[WIFI] 802.11w sin IGTK: las desautenticaciones de difusión se ignoran\n");
        /* WPA1: la GTK llega en un saludo de grupo aparte; hasta entonces no hay difusión */
        if (W->sup.ngtk) ficou_conectado();
        break;
    case WPA_GTK_NOVA:
        enviar_eapol(W->eapol_resp, nr);
        instalar_chaves(false);
        klog("[WIFI] clave de grupo renovada (id %u%s)\n", W->sup.gtk_id, W->sup.tem_igtk ? ", con IGTK" : "");
        if (W->estado == WIFI_SAUDACAO && W->chaves_ok) ficou_conectado();
        break;
    case WPA_ERRO_MIC:
        klog("[WIFI] EAPOL con MIC que no cuadra: descartado\n");
        break;
    case WPA_ERRO:
        klog("[WIFI] EAPOL no valido o repetido: descartado\n");
        break;
    }
}

/* Un fallo de Michael (TKIP) con el ICV bien: se avisa al punto de acceso y,
 * si es el segundo en 60 s, contramedidas (12.8.2): desautenticación con el
 * motivo 14 y 60 s sin conectarse a redes con TKIP. */
static void michael_falhou(bool de_par)
{
    wifi_ad_t *const W = wa_atual();
    klog("[WIFI] fallo de Michael (TKIP, clave %s): se avisa al punto de acceso\n", de_par ? "de par" : "de grupo");
    uint32_t nr;
    CRIPTO(nr = wpa_falha_mic(&W->sup, de_par, W->mic_resp));
    if (nr) enviar_eapol(W->mic_resp, nr);
    bool segundo = W->houve_falha_mic && !passou(W->falha_mic_em + 60 * TIQUES_POR_SEGUNDO);
    W->houve_falha_mic = true;
    W->falha_mic_em = agora();
    if (segundo) {
        W->tkip_bloqueado_ate = agora() + 60 * TIQUES_POR_SEGUNDO;
        if (!W->tkip_bloqueado_ate) W->tkip_bloqueado_ate = 1;
        enviar_deauth(14);   /* motivo 14: fallo de MIC */
        desconectar("contramedidas de TKIP: dos fallos de Michael en 60 s; 60 s sin conectarse con TKIP", false);
    }
}

/* Un MSDU (LLC/SNAP, tipo y carga) -> Ethernet, con su destino y su origen. */
static void entregar_msdu(const uint8_t *destino, const uint8_t *origem, const uint8_t *c, uint32_t nc, bool protegida,
                          bool eapol_ok)
{
    wifi_ad_t *const W = wa_atual();
    if (nc < 8 || c[0] != 0xAA || c[1] != 0xAA || c[2] != 0x03) return;
    uint16_t tipo = (uint16_t)(c[6] << 8 | c[7]);
    if (tipo == 0x888E) { if (eapol_ok) eapol_chegou(c + 8, nc - 8); return; }
    if (W->modo != MODO_ABERTA && (!W->chaves_ok || !protegida)) return;   /* el puerto no está abierto */
    uint32_t carga = nc - 8;
    if (carga + 14 > ETH_MAX) return;
    memcpy(W->msdu_eth, destino, 6);
    memcpy(W->msdu_eth + 6, origem, 6);
    W->msdu_eth[12] = (uint8_t)(tipo >> 8); W->msdu_eth[13] = (uint8_t)tipo;
    memcpy(W->msdu_eth + 14, c + 8, carga);
    entregar_eth(W->msdu_eth, carga + 14);
}

/* D238: A-MSDU (IEEE 802.11-2020, 9.3.2.2.2). Una estación HT tiene que saber
 * recibirlo (anunciamos 3839 bytes) aunque no haya Block Ack: varios MSDU en
 * una trama, cada uno con destino, origen y longitud (2 bytes, big endian)
 * delante y rellenado a 4 bytes. Como Linux contra el ataque de agregación
 * (FragAttacks, CVE-2020-24588), se tira el A-MSDU cuyo primer destino es una
 * cabecera LLC/SNAP: es una trama normal con el bit de A-MSDU cambiado. El
 * EAPOL dentro de un A-MSDU no se acepta. */
static void amsdu_chegou(const uint8_t *c, uint32_t nc, bool protegida)
{
    static const uint8_t snap[6] = { 0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00 };
    if (nc >= 6 && !memcmp(c, snap, 6)) return;
    uint32_t i = 0;
    while (i + 14 <= nc) {
        uint32_t l = (uint32_t)(c[i + 12] << 8 | c[i + 13]);
        if (i + 14 + l > nc) return;
        entregar_msdu(c + i, c + i + 6, c + i + 14, l, protegida, false);
        i += (14 + l + 3) & ~3u;
    }
}

/* Trama de datos del punto de acceso: 802.11 -> Ethernet. */
static void dados_chegou(const uint8_t *q, uint32_t n, bool decifrada)
{
    wifi_ad_t *const W = wa_atual();
    if ((q[1] & 0x03) != 0x02) return;                      /* solo desde el sistema de distribución */
    if (memcmp(q + 10, W->alvo.bssid, 6) != 0) return;
    if (q[0] & 0x40) return;                                /* sin datos (nulos) */
    if (!memcmp(q + 16, W->chip.mac, 6)) return;               /* nuestra propia difusión, devuelta por el AP */
    uint32_t cab = 24;
    bool qos = (q[0] & 0x80) != 0;
    int tid = 16;
    if (qos) { tid = q[24] & 0x0F; cab += 2; if (q[1] & 0x80) cab += 4; }
    if (n < cab + 8) return;
    const uint8_t *c = q + cab;
    uint32_t nc = n - cab;
    bool protegida = (q[1] & 0x40) != 0;
    bool grupo = (q[4] & 1) != 0;
    uint8_t cifra = W->modo == MODO_WEP ? WPA_CIFRA_WEP40 : grupo ? W->par.cifra_grupo : W->par.cifra_par;
    if (protegida && cifra == WPA_CIFRA_CCMP) {
        /* Como el urtwn de OpenBSD, se confía en el descifrado del chip (con
         * las claves en la CAM): una trama con MIC malo llega con ICVERR y
         * rtl8188eu.c ya la tiró. El bit 27 del descriptor (SWDEC en el
         * fabricante: «hay que descifrar por software») solo se cuenta. */
        if (!decifrada && (W->via_pci || via_rt())) {
            /* D280: el AR9485 trae la trama cifrada (el descifrado por hardware va apagado): CCMP
             * por software, con la clave de par o la de grupo, en una copia. */
            if (!W->chaves_ok || n > sizeof W->cq || nc < 16 || !(c[3] & 0x20)) return;
            if (grupo && (W->sup.ngtk != 16 || (c[3] >> 6) != W->sup.gtk_id)) return;
            memcpy(W->cq, q, n);
            uint64_t pn;
            uint32_t claro;
            if (ccmp_decifrar(W->cq, cab, n, grupo ? W->sup.gtk : W->sup.ptk + 32, &pn, &claro) != CIFRA_OK) return;
            uint64_t *ult = grupo ? &W->pn_rx_grupo : &W->pn_rx_par[tid];
            if (pn <= *ult) return;                         /* repetida */
            *ult = pn;
            c = W->cq + cab + 8;
            nc = claro;
        } else {
            if (!decifrada) W->swdec++;
            if (!W->chaves_ok || nc < 16 || !(c[3] & 0x20)) return;
            uint64_t pn = ccmp_pn(c);
            uint64_t *ult = grupo ? &W->pn_rx_grupo : &W->pn_rx_par[tid];
            if (pn <= *ult) return;                         /* repetida */
            *ult = pn;
            c += 8;
            nc -= 16;                                       /* cabecera CCMP y MIC */
        }
    } else if (protegida) {
        /* TKIP y WEP: el chip no tiene la clave (no va a la CAM) y la trama
         * llega cifrada; se descifra aquí (D220), en una copia. */
        if (!W->chaves_ok || n > sizeof W->rq) return;
        memcpy(W->rq, q, n);
        uint32_t claro = 0;
        if (cifra == WPA_CIFRA_WEP40) {
            if (wep_decifrar(W->rq, cab, n, W->chave_wep, W->nchave_wep, &claro) != CIFRA_OK) return;
            c = W->rq + cab + 4;
        } else if (cifra == WPA_CIFRA_TKIP) {
            if (nc < 8 + 12 || !(c[3] & 0x20)) return;
            if (grupo && (c[3] >> 6) != W->sup.gtk_id) return;   /* otra clave de grupo (la vieja) */
            if (grupo && W->sup.ngtk != 32) return;
            uint64_t tsc = tkip_tsc(c);
            uint64_t *ult = grupo ? &W->pn_rx_grupo : &W->pn_rx_par[tid];
            if (tsc <= *ult) return;                         /* repetida: antes de Michael */
            const uint8_t *tk = grupo ? W->sup.gtk : W->sup.ptk + 32;
            const uint8_t *mic = grupo ? W->sup.gtk + 16 : W->sup.ptk + 48;   /* Michael del autenticador */
            int r = tkip_decifrar(W->rq, cab, n, tk, mic, &claro);
            if (r == CIFRA_ERRO_MIC) { michael_falhou(!grupo); return; }
            if (r != CIFRA_OK) return;
            *ult = tsc;
            c = W->rq + cab + 8;
        } else return;
        nc = claro;
    }
    if (qos && (q[24] & 0x80)) { amsdu_chegou(c, nc, protegida); return; }   /* D238 */
    entregar_msdu(q + 4, q + 16, c, nc, protegida, true);
}

/* ------------------------------------------------------------ recepción */

static void guardar_bss(const uint8_t *q, uint32_t n, int rssi)
{
    wifi_ad_t *const W = wa_atual();
    if (n < 36) return;
    const uint8_t *b = q + 24;
    bss_t novo;
    memset(&novo, 0, sizeof novo);
    memcpy(novo.bssid, q + 16, 6);
    novo.intervalo = (uint16_t)(b[8] | b[9] << 8);
    novo.capacidade = (uint16_t)(b[10] | b[11] << 8);
    if (!(novo.capacidade & 1)) return;                     /* no es un punto de acceso (ad hoc) */
    wpa_analisar_ies(b + 12, n - 36, (novo.capacidade & 0x10) != 0, &novo.i);
    wn_analisar_ies(b + 12, n - 36, &novo.n);
    novo.rssi = (int8_t)rssi;
    novo.canal_rx = W->chip.canal;
    if (!novo.i.canal) novo.i.canal = W->chip.canal;
    if (novo.i.canal != W->chip.canal) return;                 /* eco de un canal vecino */
    novo.visto = agora();
    int k = -1;
    for (int i = 0; i < W->nredes; i++) if (!memcmp(W->redes[i].bssid, novo.bssid, 6)) { k = i; break; }
    if (k < 0) {
        if (W->nredes < MAX_REDES) k = W->nredes++;
        else {
            k = 0;
            for (int i = 1; i < W->nredes; i++) if (W->redes[i].rssi < W->redes[k].rssi) k = i;
            if (W->redes[k].rssi >= novo.rssi) return;
        }
    } else if (!novo.i.nssid && W->redes[k].i.nssid) {         /* la baliza oculta no borra el nombre del sondeo */
        novo.i.nssid = W->redes[k].i.nssid;
        memcpy(novo.i.ssid, W->redes[k].i.ssid, novo.i.nssid);
    }
    W->redes[k] = novo;
}

/* Trama de gestión protegida (802.11w): CCMP por software con la clave de
 * par y el contador de gestión aparte. Si el chip dice que ya la descifró y
 * el software no puede, solo se cuenta (para verlo con el pincho real). */
static bool abrir_gestao(const uint8_t *q, uint32_t n, bool decifrada, const uint8_t **corpo, uint32_t *nc)
{
    wifi_ad_t *const W = wa_atual();
    if (n > sizeof W->gestao_q || n < 24 + 16) return false;
    memcpy(W->gestao_q, q, n);
    uint64_t pn;
    uint32_t claro;
    if (ccmp_decifrar(W->gestao_q, 24, n, W->sup.ptk + 32, &pn, &claro) != CIFRA_OK) {
        if (decifrada) W->gestao_hw++;
        return false;
    }
    if (pn <= W->pn_rx_gestao) return false;                  /* repetida */
    W->pn_rx_gestao = pn;
    *corpo = W->gestao_q + 24 + 8;
    *nc = claro;
    return true;
}

static void iniciar_sa_query(void)
{
    wifi_ad_t *const W = wa_atual();
    if (W->saq_ativa || W->estado != WIFI_CONECTADO) return;
    aleatorio_bytes(&W->saq_id, sizeof W->saq_id);
    W->saq_ativa = true;
    W->saq_ate = agora() + TIQUES_POR_SEGUNDO;
    W->saq_reenvio = agora() + TIQUES_POR_SEGUNDO / 3;
    klog("[WIFI] desautenticación sin proteger con 802.11w: consulta SA\n");
    enviar_sa_query(0, W->saq_id);
}

static void chegou(const uint8_t *q, uint32_t n, int rssi, bool decifrada)
{
    wifi_ad_t *const W = wa_atual();
    W->rx_quadros++;
    if (n < 24) return;
    uint8_t tipo = q[0] & 0x0C, sub = q[0] >> 4;
    if (tipo == 0x08) {
        bool associado = W->estado == WIFI_SAUDACAO || W->estado == WIFI_CONECTADO || (W->estado == WIFI_CONECTANDO && W->resp_assoc == 0);
        if (associado && (!memcmp(q + 4, W->chip.mac, 6) || (q[4] & 1))) dados_chegou(q, n, decifrada);
        return;
    }
    if (tipo != 0x00) return;
    if (sub == 8 || sub == 5) {                             /* baliza o respuesta de sondeo */
        if (sub == 5 && !memcmp(q + 4, W->chip.mac, 6)) W->respostas_sondeo++;
        if (W->buscando) guardar_bss(q, n, rssi);
        if (W->estado >= WIFI_CONECTANDO && W->estado <= WIFI_CONECTADO && !memcmp(q + 16, W->alvo.bssid, 6)) {
            W->ultima_baliza = agora();
            W->balizas++;
            W->sinal = (W->sinal * 7 + rssi) / 8;
        }
        return;
    }
    bool robusta = sub == 12 || sub == 10 || sub == 13;     /* desautenticación, desasociación, acción */
    bool ligado = W->estado >= WIFI_CONECTANDO && W->estado <= WIFI_CONECTADO;
    if (robusta && (q[4] & 1)) {
        /* De difusión: solo cuenta con la 802.11w y el BIP correcto (D220);
         * sin ella se ignora, como siempre (la pérdida de balizas lo nota). */
        uint64_t ipn;
        bool bip = false;
        if (sub != 13 && ligado && pmf_ativa() && W->sup.tem_igtk && !memcmp(q + 16, W->alvo.bssid, 6) && n >= 26)
            CRIPTO(bip = bip_verificar(q, n, W->sup.igtk, W->sup.igtk_id, &ipn));   /* D604: el búfer del BIP es de todos */
        if (bip && ipn > W->ipn_rx) {
            W->ipn_rx = ipn;
            char m[80];
            snformatar(m, sizeof m, "el punto de acceso cortó la conexión (motivo %u, difusión con BIP)", (unsigned)(q[24] | q[25] << 8));
            desconectar(m, false);
        }
        return;
    }
    if (memcmp(q + 4, W->chip.mac, 6) != 0 || memcmp(q + 16, W->alvo.bssid, 6) != 0) return;
    const uint8_t *b = q + 24;
    uint32_t nb = n - 24;
    if (robusta && pmf_ativa()) {
        if (!(q[1] & 0x40)) {
            /* Sin proteger con la 802.11w activa: puede ser falsa. Una
             * desautenticación abre la consulta SA (11.13): si el punto de
             * acceso no contesta protegido en 1 s, se da por buena. */
            if (sub != 13) iniciar_sa_query();
            return;
        }
        if (!abrir_gestao(q, n, decifrada, &b, &nb)) return;
    } else if (q[1] & 0x40) return;                       /* protegida sin 802.11w: no es para nosotros */
    if (sub == 11 && nb >= 6) {                             /* autenticación (abierta, clave compartida o SAE) */
        uint16_t st = (uint16_t)(b[4] | b[5] << 8);
        W->nauth_corpo = nb < sizeof W->auth_corpo ? nb : sizeof W->auth_corpo;
        memcpy(W->auth_corpo, b, W->nauth_corpo);
        W->auth_alg = (uint16_t)(b[0] | b[1] << 8);
        W->auth_seq = (uint16_t)(b[2] | b[3] << 8);
        W->resp_auth = st;
    } else if (sub == 13 && nb >= 4 && b[0] == 8) {        /* consulta SA (solo protegida) */
        uint16_t id = (uint16_t)(b[2] | b[3] << 8);
        if (b[1] == 0) enviar_sa_query(1, id);
        else if (b[1] == 1 && W->saq_ativa && id == W->saq_id) {
            W->saq_ativa = false;
            klog("[WIFI] consulta SA respondida: la desautenticación sin proteger era falsa\n");
        }
    } else if (sub == 13 && nb >= 2 && b[0] == WN_CAT_BLOCK_ACK) {   /* D238: Block Ack */
        if (b[1] == WN_ADDBA_PEDIDO) recusar_addba(b, nb);
        /* DELBA y lo demás: no hay acuerdos que deshacer */
    } else if ((sub == 1 || sub == 3) && nb >= 6) {        /* respuesta de asociación */
        uint16_t st = (uint16_t)(b[2] | b[3] << 8);
        W->aid = (uint16_t)((b[4] | b[5] << 8) & 0x3FFF);
        wn_ap_t ra;
        wn_analisar_ies(b + 6, nb - 6, &ra);
        W->resp_assoc_ht = ra.ht;                              /* D238: el punto de acceso nos acepta como HT */
        W->resp_assoc = st;
    } else if (sub == 12 || sub == 10) {                    /* desautenticación o desasociación */
        if (W->estado >= WIFI_CONECTANDO && W->estado <= WIFI_CONECTADO) {
            char m[80];
            snformatar(m, sizeof m, "el punto de acceso cortó la conexión (motivo %u)", nb >= 2 ? (unsigned)(b[0] | b[1] << 8) : 0u);
            desconectar(m, false);
        }
    }
}

/* Recibe durante unos tiques (o hasta que «parar» se cumpla). */
static void escutar(uint32_t tiques, volatile int *parar)
{
    wifi_ad_t *const W = wa_atual();
    uint32_t fim = agora() + tiques;
    while (!passou(fim) && W->chip.presente) {
        int r = drv_receber(&W->chip, chegou);
        if (parar && *parar >= 0) return;
        if (r <= 0) dormir_tiques(1);
    }
}

/* ------------------------------------------------------------ AIC8800 (D499) */

/* Una trama de datos ya en Ethernet: el EAPOL al suplicante y lo demás, conectados, a la pila IP. */
static void aic_eth(const uint8_t *eth, uint32_t n, int rssi, bool eapol)
{
    wifi_ad_t *const W = wa_atual();
    W->rx_quadros++;
    W->sinal = (W->sinal * 7 + rssi) / 8;
    if (eapol) {
        if (n > 14 && W->estado >= WIFI_CONECTANDO && W->estado <= WIFI_CONECTADO) eapol_chegou(eth + 14, n - 14);
        return;
    }
    if (W->estado == WIFI_CONECTADO) entregar_eth(eth, n);
}

static void aic_ind(uint16_t id, const uint8_t *par_, uint16_t npar)
{
    wifi_ad_t *const W = wa_atual();
    aic_pacote_t p;
    memset(&p, 0, sizeof p);
    p.tipo = AIC_USB_CFG_RESP;
    p.id = id;
    p.par = par_;
    p.npar = npar;
    if (id == AIC_SCANU_RESULT_IND) {
        aic_resultado_t r;
        if (W->buscando && aic_resultado(&p, &r)) {
            W->chip.canal = (uint8_t)aic_canal_de(r.freq);
            guardar_bss(r.q, r.n, r.rssi);
        }
    } else if (id == AIC_SCANU_START_CFM) {
        W->aic_busca_fim = true;
    } else if (id == AIC_SM_CONNECT_IND) {
        aic_conexao_t c;
        if (aic_conexao(&p, &c)) {
            W->aid = c.aid;
            klog("[WIFI] AIC8800: SM_CONNECT_IND estado %u, AP en la estación %u, AID %u, %s\n", c.estado, c.ap_idx, c.aid,
                 c.qos ? "QoS" : "sin QoS");
            W->resp_assoc = c.estado;
        }
    } else if (id == AIC_SM_DISCONNECT_IND) {
        unsigned motivo = npar >= 2 ? (unsigned)(par_[0] | par_[1] << 8) : 0;
        klog("[WIFI] AIC8800: SM_DISCONNECT_IND (motivo %u)\n", motivo);
        if (W->estado >= WIFI_CONECTANDO && W->estado <= WIFI_CONECTADO) {
            char m[80];
            snformatar(m, sizeof m, "el punto de acceso o el firmware cortó la conexión (motivo %u)", motivo);
            W->chaves_ok = false;
            wpa_apagar(&W->sup, sizeof W->sup);
            bool estava = W->estado == WIFI_CONECTADO;
            W->estado = WIFI_PRONTO;
            anotar_erro(m);
            if (estava) rede_wifi_conectada_n(W->idx, false);
        }
    } else if (id == AIC_ME_TKIP_MIC_FAILURE_IND) {
        klog("[WIFI] AIC8800: fallo de Michael (TKIP) según el firmware\n");
    } else if (id == AIC_SM_EXTERNAL_AUTH_IND) {
        klog("[WIFI] AIC8800: el firmware pide autenticación externa (SAE): todavía no\n");
    } else if (id == AIC_SCANU_START_CFM_ADD || id == AIC_ME_TX_CREDITS_UPDATE_IND) {
    } else if (id == AIC_MM_AVISO_PERIODICO || id == 0x0044) {
        /* D515: avisos de la tarea MM que el firmware repite sin que se haya pedido nada (el 0x004f de 12 bytes
         * llega cada pocos segundos; el 0x0044 de 4, de vez en cuando). Nada que atender: solo se cuentan. */
        W->ind_ignoradas++;
    } else if (++W->aic_desconhecidas <= 20) {
        klog("[WIFI] AIC8800: mensaje %04x (tarea %u, %u bytes) sin atender\n", id, (unsigned)AIC_MSG_T(id), npar);
    }
}

/* ------------------------------------------------------------ búsqueda */

/* D516: cada trama de la búsqueda de la Intel, con su canal (el eco de canal vecino lo compara con chip.canal). */
static void iwl_quadro(const uint8_t *q, uint32_t n, int dbm, uint8_t canal)
{
    wifi_ad_t *const W = wa_atual();
    W->chip.canal = canal;
    chegou(q, n, dbm, false);
}

static void buscar(const pedido_wifi_t *oculta)
{
    wifi_ad_t *const W = wa_atual();
    bool conectado = W->estado == WIFI_CONECTADO;
    if (conectado) return;   /* conectado: la lista se queda como estaba (no se deja la red) */
    if (via_iwl()) {   /* D516 fase B: búsqueda pasiva del firmware en los canales de la NVM (2,4 y 5 GHz) */
        iwl_desassociar();   /* lo que dejara un intento de conexión fallido */
        W->buscando = true;
        W->nredes = 0;
        const char *m = "";
        int r = iwl_buscar(iwl_quadro, &m);
        W->buscando = false;
        W->buscas++;
        if (r < 0) {
            klog("[WIFI] Intel: la búsqueda falló: %s\n", m);
            anotar_erro(m);
            if (!iwl_info()->arrancou || txt_compara_n(m, "la tarjeta falló", 16) == 0) W->estado = WIFI_FALHOU;
        }
        klog("[WIFI] busqueda: %d redes\n", W->nredes);
        return;
    }
    if (via_aic()) {
        /* D499: la búsqueda la hace el firmware (canales 1-13); las balizas y respuestas llegan
         * en SCANU_RESULT_IND y SCANU_START_CFM dice que acabó. */
        W->buscando = true;
        W->nredes = 0;
        W->aic_busca_fim = false;
        const char *s = oculta && oculta->ssid[0] ? oculta->ssid : "";
        if (aic8800_buscar(&W->chip, (const uint8_t *)s, (uint8_t)txt_tamanho(s)) == 0) {
            uint32_t fim = agora() + 8 * TIQUES_POR_SEGUNDO;
            while (!W->aic_busca_fim && !passou(fim) && W->chip.presente)
                if (drv_receber(&W->chip, chegou) <= 0) dormir_tiques(1);
            if (!W->aic_busca_fim) klog("[WIFI] AIC8800: la búsqueda no terminó en 8 s (sin SCANU_START_CFM)\n");
        } else klog("[WIFI] AIC8800: el firmware no aceptó la búsqueda\n");
        W->buscando = false;
        W->buscas++;
        klog("[WIFI] busqueda: %d redes\n", W->nredes);
        return;
    }
    uint32_t transf0 = W->chip.rx_transf;
    W->buscando = true;
    W->nredes = 0;
    drv_modo_busca(&W->chip, true);
    for (uint8_t c = 1; c <= 13 && W->chip.presente; c++) {
        drv_canal(&W->chip, c);
        enviar_sondeo((const uint8_t *)"", 0);
        if (oculta && oculta->ssid[0]) enviar_sondeo((const uint8_t *)oculta->ssid, (uint8_t)txt_tamanho(oculta->ssid));
        escutar(TIQUES_POR_SEGUNDO / 5, (volatile int *)0);
    }
    drv_modo_busca(&W->chip, false);
    W->buscando = false;
    W->buscas++;
    klog("[WIFI] busqueda: %d redes\n", W->nredes);
    if (W->chip.rx_fila && W->chip.rx_transf == transf0 && W->chip.presente) {
        /* D238: 13 canales sin una sola transferencia de recepción: la cola no
         * funciona con este controlador. Se vuelve a una lectura cada vez y se
         * repite la búsqueda. */
        klog("[WIFI] la cola de recepción no trajo nada en la búsqueda: una lectura cada vez (D215)\n");
        drv_rx_simples(&W->chip);
        buscar(oculta);
    }
}

/* ------------------------------------------------------------ conexión */

static bool suportada(const bss_t *b)
{
    wpa_par_t p;
    return b->i.seguranca == WPA_SEG_ABERTA || b->i.seguranca == WPA_SEG_WEP || wpa_escolher(&b->i, true, true, &p);
}

/* El PWE de SAE (cazar y picotear) de este punto de acceso, si se trajo. */
static const uint8_t *pwe_de(const pedido_wifi_t *p, const uint8_t bssid[6])
{
    for (int i = 0; i < p->npwe && i < WIFI_MAX_PWE; i++)
        if (!memcmp(p->pwe[i].bssid, bssid, 6)) return p->pwe[i].pwe;
    return (const uint8_t *)0;
}

/* ¿Hay con qué hacer SAE con este punto de acceso? *h2e = con hash-to-element. */
static bool sae_possivel(const bss_t *b, const pedido_wifi_t *p, bool *h2e)
{
    *h2e = false;
    if (b->i.h2e && p->tem_pt) { *h2e = true; return true; }
    return !b->i.so_h2e && pwe_de(p, b->bssid) != (const uint8_t *)0;
}

/* Las credenciales sirven para la red (también para las recordadas). */
static bool credenciais_servem(const bss_t *b, const pedido_wifi_t *p)
{
    if (b->i.seguranca == WPA_SEG_ABERTA) return true;
    if (b->i.seguranca == WPA_SEG_WEP) return p->nwep == 5 || p->nwep == 13;
    bool h2e;
    wpa_par_t x;
    return wpa_escolher(&b->i, sae_possivel(b, p, &h2e), p->tem_pmk != 0, &x);
}

static int melhor(const char *ssid)
{
    wifi_ad_t *const W = wa_atual();
    int k = -1, n = (int)txt_tamanho(ssid);
    for (int i = 0; i < W->nredes; i++)
        if (W->redes[i].i.nssid == n && !memcmp(W->redes[i].i.ssid, ssid, (uint32_t)n) && (k < 0 || W->redes[i].rssi > W->redes[k].rssi))
            k = i;
    return k;
}

static const char *nome_modo(void)
{
    wifi_ad_t *const W = wa_atual();
    if (W->modo == MODO_ABERTA) return "abierta";
    if (W->modo == MODO_WEP) return W->nchave_wep == 13 ? "WEP de 104 bits: INSEGURA" : "WEP de 40 bits: INSEGURA";
    if (W->modo == MODO_SAE) return W->par.h2e ? "WPA3-SAE (H2E) CCMP, 802.11w" : "WPA3-SAE CCMP, 802.11w";
    if (W->par.wpa1) return W->par.cifra_par == WPA_CIFRA_TKIP ? "WPA-PSK TKIP" : "WPA-PSK CCMP";
    if (W->par.cifra_par == WPA_CIFRA_TKIP) return "WPA2-PSK TKIP";
    if (W->par.cifra_grupo == WPA_CIFRA_TKIP) return "WPA2-PSK CCMP, grupo TKIP";
    if (W->par.akm == 6) return "WPA2-PSK-SHA256 CCMP, 802.11w";
    return W->par.pmf ? "WPA2-PSK CCMP, 802.11w" : "WPA2-PSK CCMP";
}

static void ficou_conectado(void)
{
    wifi_ad_t *const W = wa_atual();
    W->estado = WIFI_CONECTADO;
    W->conectado_em = agora();
    W->ultima_baliza = agora();
    W->erro[0] = 0;
    char m[24];
    ofuscar(m, sizeof m, W->alvo.bssid);
    klog("[WIFI] conectado (%s, canal %u, %s)\n", m, W->alvo.i.canal, nome_modo());
    if (W->modo == MODO_WEP) klog("[WIFI] AVISO: WEP no protege: cualquiera cerca puede leer y falsificar el tráfico\n");
    if (W->modo >= MODO_WPA && (W->par.cifra_par == WPA_CIFRA_TKIP || W->par.cifra_grupo == WPA_CIFRA_TKIP))
        klog("[WIFI] AVISO: TKIP está obsoleto; mejor WPA2-AES o WPA3 en el router\n");
    W->swdec = 0;
    W->gestao_hw = 0;
    rede_wifi_conectada_n(W->idx, true);
}

static void desconectar(const char *motivo, bool avisar_ap)
{
    wifi_ad_t *const W = wa_atual();
    bool estava = W->estado == WIFI_CONECTADO;
    if (avisar_ap && !via_aic() && W->estado >= WIFI_CONECTANDO && W->estado <= WIFI_CONECTADO) enviar_deauth(3);   /* la estación se va */
    if (W->estado >= WIFI_CONECTANDO && W->estado <= WIFI_CONECTADO) drv_desassociado(&W->chip);
    W->chaves_ok = false;
    W->saq_ativa = false;
    wpa_apagar(&W->sup, sizeof W->sup);
    wpa_apagar(&W->sae, sizeof W->sae);
    wpa_apagar(W->chave_wep, sizeof W->chave_wep);
    W->nchave_wep = 0;
    if (W->chip.presente && W->estado != WIFI_FALHOU && W->estado != WIFI_SEM_FIRMWARE) W->estado = WIFI_PRONTO;
    if (motivo) anotar_erro(motivo);
    if (estava) rede_wifi_conectada_n(W->idx, false);
    if (estava && W->swdec) klog("[WIFI] %u tramas cifradas llegaron con SWDEC\n", W->swdec);
    if (estava && W->gestao_hw) klog("[WIFI] %u tramas de gestión protegidas que el chip dijo descifrar y no se pudieron leer\n", W->gestao_hw);
    bool i0 = int_salva_desliga();
    W->tx_qtd = W->rx_qtd = 0;
    int_restaura(i0);
}

/* Espera una autenticación del punto de acceso con ese algoritmo (y, si seq
 * no es 0, ese paso), mandando antes la trama que ya está en «tq». */
static bool esperar_auth(uint16_t alg, uint16_t seq, uint32_t tiques)
{
    wifi_ad_t *const W = wa_atual();
    uint32_t fim = agora() + tiques;
    while (!passou(fim) && W->chip.presente) {
        W->resp_auth = -1;
        escutar(fim - agora(), &W->resp_auth);
        if (W->resp_auth >= 0 && W->auth_alg == alg && (!seq || W->auth_seq == seq)) return true;
    }
    return false;
}

/* Autenticación de clave compartida (WEP, 12.3.3.3): el reto del paso 2 vuelve
 * en el paso 3 cifrado con WEP. */
static bool auth_compartida(void)
{
    wifi_ad_t *const W = wa_atual();
    for (int t = 0; t < 3 && W->chip.presente; t++) {
        enviar_auth(1, 1, 0, (const uint8_t *)0, 0);
        if (!esperar_auth(1, 2, TIQUES_POR_SEGUNDO / 3)) continue;
        if (W->resp_auth != 0) { anotar_erro("el punto de acceso rechazó la clave compartida (WEP)"); return false; }
        const uint8_t *e = W->auth_corpo + 6;
        if (W->nauth_corpo < 6 + 2 || e[0] != 16 || e[1] == 0 || W->nauth_corpo < 6 + 2u + e[1]) {
            anotar_erro("el reto de la clave compartida no llegó bien");
            return false;
        }
        uint32_t k = cab_gestao(11, W->alvo.bssid, W->alvo.bssid);
        W->tq[k++] = 1; W->tq[k++] = 0; W->tq[k++] = 3; W->tq[k++] = 0; W->tq[k++] = 0; W->tq[k++] = 0;
        memcpy(W->tq + k, e, 2u + e[1]);
        k += 2u + e[1];
        k = wep_cifrar(W->tq, 24, k, W->chave_wep, W->nchave_wep, W->iv_wep++ & 0xFFFFFF, 0);
        if (drv_enviar(&W->chip, W->tq, k, R88E_TX_GESTAO, false) == 0) W->tx_quadros++;
        if (!esperar_auth(1, 4, TIQUES_POR_SEGUNDO / 2)) continue;
        if (W->resp_auth == 0) return true;
        anotar_erro("la clave WEP no es correcta (el punto de acceso rechazó el reto)");
        return false;
    }
    anotar_erro("el punto de acceso no responde a la clave compartida (WEP)");
    return false;
}

/* SAE (12.4): Commit y Confirm con el grupo 19. El PWE sale del PT (H2E) o
 * viene ya calculado por el programa «wifi» (cazar y picotear). */
static bool auth_sae(void)
{
    wifi_ad_t *const W = wa_atual();
    uint8_t pwe[SAE_PONTO_TAM];
    if (W->par.h2e) {
        bool pt_ok;
        CRIPTO(pt_ok = sae_pwe_de_pt(W->pedido.pt, W->chip.mac, W->alvo.bssid, pwe));   /* D604: tablas de la P-256 */
        if (!pt_ok) { anotar_erro("el PT de SAE recordado no vale"); return false; }
    } else {
        const uint8_t *x = pwe_de(&W->pedido, W->alvo.bssid);
        if (!x) { anotar_erro("WPA3: falta el PWE de este punto de acceso (vuelve a dar la contraseña)"); return false; }
        memcpy(pwe, x, sizeof pwe);
    }
    bool ok = false;
    for (int t = 0; t < 8 && !ok; t++) {
        uint8_t r[32], m[32];
        aleatorio_bytes(r, sizeof r);
        aleatorio_bytes(m, sizeof m);
        CRIPTO(ok = sae_commit(&W->sae, pwe, r, m));
        wpa_apagar(r, sizeof r);
        wpa_apagar(m, sizeof m);
    }
    wpa_apagar(pwe, sizeof pwe);
    if (!ok) { anotar_erro("no se pudo preparar el Commit de SAE"); return false; }
    uint32_t nficha = 0;
    uint16_t estado_commit = W->par.h2e ? 126 : 0;   /* 126: SAE con hash-to-element */
    bool commit_ok = false;
    for (int t = 0; t < 6 && !commit_ok && W->chip.presente; t++) {
        uint32_t k = 0;
        W->sae_corpo[k++] = SAE_GRUPO; W->sae_corpo[k++] = 0;
        if (nficha && !W->par.h2e) { memcpy(W->sae_corpo + k, W->sae_ficha, nficha); k += nficha; }
        memcpy(W->sae_corpo + k, W->sae.escalar, 32); k += 32;
        memcpy(W->sae_corpo + k, W->sae.elemento, 64); k += 64;
        if (nficha && W->par.h2e) {             /* con H2E, dentro de su elemento (255, extensión 93) */
            W->sae_corpo[k++] = 255; W->sae_corpo[k++] = (uint8_t)(1 + nficha); W->sae_corpo[k++] = 93;
            memcpy(W->sae_corpo + k, W->sae_ficha, nficha); k += nficha;
        }
        enviar_auth(3, 1, estado_commit, W->sae_corpo, k);
        if (!esperar_auth(3, 1, TIQUES_POR_SEGUNDO / 2)) continue;
        const uint8_t *b = W->auth_corpo + 6;
        uint32_t nb = W->nauth_corpo - 6;
        if (W->resp_auth == 76) {               /* el punto de acceso pide la sae_ficha */
            if (nb < 2) continue;
            b += 2; nb -= 2;
            if (W->par.h2e && nb >= 3 && b[0] == 255 && b[2] == 93 && b[1] >= 1 && 2u + b[1] <= nb) { nb = b[1] - 1u; b += 3; }
            nficha = nb < sizeof W->sae_ficha ? nb : sizeof W->sae_ficha;
            memcpy(W->sae_ficha, b, nficha);
            klog("[WIFI] SAE: el punto de acceso pide un anti-clogging token (%u bytes)\n", nficha);
            continue;
        }
        if (W->resp_auth == 77) { anotar_erro("el punto de acceso no admite el grupo 19 (P-256) de SAE"); return false; }
        if (W->resp_auth != estado_commit) {
            char e[80];
            snformatar(e, sizeof e, "el punto de acceso rechazó el Commit de SAE (estado %d)", W->resp_auth);
            anotar_erro(e);
            return false;
        }
        if (nb < 2 + 32 + 64 || b[0] != SAE_GRUPO || b[1] != 0) { anotar_erro("Commit de SAE mal formado"); return false; }
        int r;
        CRIPTO(r = sae_processar_commit(&W->sae, b + 2, b + 34));
        if (r < 0) {
            klog("[WIFI] SAE: Commit del punto de acceso rechazado (%d)\n", r);
            anotar_erro("el Commit de SAE del punto de acceso no es válido");
            return false;
        }
        commit_ok = true;
    }
    if (!commit_ok) { anotar_erro("el punto de acceso no responde al SAE"); return false; }
    uint8_t c[2 + 32];
    c[0] = 1; c[1] = 0;                      /* send-confirm = 1 */
    CRIPTO(sae_confirmar(&W->sae, 1, c + 2));
    for (int t = 0; t < 4 && W->chip.presente; t++) {
        enviar_auth(3, 2, 0, c, sizeof c);
        if (!esperar_auth(3, 2, TIQUES_POR_SEGUNDO / 2)) continue;
        if (W->resp_auth != 0 || W->nauth_corpo < 6 + 2 + 32) break;
        uint16_t sc = (uint16_t)(W->auth_corpo[6] | W->auth_corpo[7] << 8);
        bool sv;
        CRIPTO(sv = sae_verificar(&W->sae, sc, W->auth_corpo + 8));
        if (sv) return true;
        break;
    }
    anotar_erro("la contraseña no es correcta (el SAE de WPA3 no terminó)");
    return false;
}

/* D499: la conexión con el AIC8800 (FullMAC): el suplicante listo, SM_CONNECT con el RSN y a esperar
 * SM_CONNECT_IND; el saludo sigue como siempre (eapol_chegou) e instalar_chaves abre el puerto. */
static void conectar_aic(void)
{
    wifi_ad_t *const W = wa_atual();
    if (W->modo == MODO_WEP) { W->estado = WIFI_PRONTO; anotar_erro("WEP todavía no con el AIC8800 (D499)"); return; }
    if (W->modo == MODO_SAE) {
        wpa_par_t p2;
        if (W->pedido.tem_pmk && wpa_escolher(&W->alvo.i, false, true, &p2)) {
            klog("[WIFI] AIC8800: WPA3 (SAE) todavía no; la red admite WPA2-PSK y se usa\n");
            W->par = p2;
            W->modo = MODO_WPA;
        } else { W->estado = WIFI_PRONTO; anotar_erro("WPA3 (SAE) todavía no con el AIC8800 (D499)"); return; }
    }
    uint16_t nies = 0;
    if (W->modo >= MODO_WPA) {
        uint8_t snonce[WPA_NONCE_TAM];
        aleatorio_bytes(snonce, sizeof snonce);
        const uint8_t *ie = W->par.wpa1 ? W->alvo.i.wpa1_ie : W->alvo.i.rsn;
        uint32_t nie = W->par.wpa1 ? W->alvo.i.nwpa1_ie : W->alvo.i.nrsn;
        wpa_sup_preparar(&W->sup, &W->par, W->pedido.pmk, W->alvo.bssid, W->chip.mac, ie, nie,
                         W->par.wpa1 ? (const uint8_t *)0 : W->alvo.i.rsnxe, W->par.wpa1 ? 0 : W->alvo.i.nrsnxe, (const uint8_t *)0, snonce);
        wpa_apagar(snonce, sizeof snonce);
        nies = (uint16_t)wpa_montar_ie(&W->par, W->aic_ies);
    }
    W->chip.canal = W->alvo.i.canal;
    W->resp_assoc = -1;
    W->usar_ht = false;
    if (aic8800_conectar(&W->chip, W->alvo.i.ssid, W->alvo.i.nssid, W->alvo.bssid, W->alvo.i.canal, W->modo >= MODO_WPA, W->aic_ies, nies) < 0) {
        W->estado = WIFI_PRONTO;
        anotar_erro("el firmware del AIC8800 no aceptó la conexión (SM_CONNECT)");
        return;
    }
    escutar(10 * TIQUES_POR_SEGUNDO, &W->resp_assoc);
    if (W->resp_assoc != 0) {
        char m[80];
        if (W->resp_assoc < 0) snformatar(m, sizeof m, "el AIC8800 no se asoció en 10 s (sin SM_CONNECT_IND)");
        else snformatar(m, sizeof m, "la conexión falló (estado %d)", W->resp_assoc);
        if (W->estado != WIFI_FALHOU && W->estado != WIFI_SEM_PINCHO) W->estado = WIFI_PRONTO;
        anotar_erro(m);
        return;
    }
    W->ultima_baliza = agora();
    if (W->modo == MODO_ABERTA) { ficou_conectado(); return; }
    if (W->estado == WIFI_CONECTANDO) W->estado = WIFI_SAUDACAO;
    if (!W->saudacao_desde) W->saudacao_desde = agora();
}

static void conectar(void)
{
    wifi_ad_t *const W = wa_atual();
    W->erro[0] = 0;
    if (via_iwl() && W->ajuste_iwlwifi < 3) { anotar_erro("conectar con la Intel necesita «iwlwifi 3» en wifi-desempenho.conf (fase C, D516)"); return; }
    ler_ajustes();
    if (!W->ajuste_filas && (W->chip.rx_fila || W->chip.tx_fila)) drv_rx_simples(&W->chip);
    int k = melhor(W->pedido.ssid);
    if (k < 0) { buscar(&W->pedido); k = melhor(W->pedido.ssid); }
    if (k < 0) { anotar_erro("no se encuentra la red"); return; }
    W->alvo = W->redes[k];
    if (!suportada(&W->alvo)) {
        anotar_erro(W->alvo.i.seguranca == WPA_SEG_OUTRA ? "la red no es WPA/WPA2/WPA3-Personal (Enterprise no se admite)" :
                    "la red usa un cifrado que no se admite");
        return;
    }
    memset(&W->par, 0, sizeof W->par);
    if (W->alvo.i.seguranca == WPA_SEG_ABERTA) W->modo = MODO_ABERTA;
    else if (W->alvo.i.seguranca == WPA_SEG_WEP) {
        if (W->pedido.nwep != 5 && W->pedido.nwep != 13) {
            anotar_erro("la red usa WEP: hace falta su clave (5 o 13 caracteres, o 10 o 26 hexadecimales)");
            return;
        }
        W->modo = MODO_WEP;
        memcpy(W->chave_wep, W->pedido.wep, W->pedido.nwep);
        W->nchave_wep = W->pedido.nwep;
    } else {
        bool h2e;
        bool com_sae = sae_possivel(&W->alvo, &W->pedido, &h2e);
        if (!wpa_escolher(&W->alvo.i, com_sae, W->pedido.tem_pmk != 0, &W->par)) {
            anotar_erro(W->alvo.i.seguranca == WPA_SEG_WPA3 ? "la red es WPA3: hace falta su contraseña" : "la red pide contraseña");
            return;
        }
        W->modo = W->par.akm == 8 ? MODO_SAE : MODO_WPA;
        W->par.h2e = W->modo == MODO_SAE && h2e;
        bool tkip = W->par.cifra_par == WPA_CIFRA_TKIP || W->par.cifra_grupo == WPA_CIFRA_TKIP;
        if (tkip && W->tkip_bloqueado_ate && !passou(W->tkip_bloqueado_ate)) {
            anotar_erro("contramedidas de TKIP en curso: espera un minuto");
            return;
        }
    }
    W->estado = WIFI_CONECTANDO;
    W->chaves_ok = false;
    W->saq_ativa = false;
    W->pn_tx = 0;
    memset(W->pn_rx_par, 0, sizeof W->pn_rx_par);
    W->pn_rx_grupo = W->pn_rx_gestao = W->ipn_rx = 0;
    aleatorio_bytes(&W->iv_wep, sizeof W->iv_wep);
    W->saudacao_desde = 0;
    W->sinal = W->alvo.rssi;
    if (via_aic()) { conectar_aic(); return; }
    drv_limpar_chaves(&W->chip);
    drv_canal(&W->chip, W->alvo.i.canal);
    drv_modo_busca(&W->chip, false);
    if (via_iwl()) {   /* D516 fase C: PHY, MAC, binding, estación y cola en la tarjeta antes de la autenticación */
        const char *m = "";
        if (iwl_preparar(W->alvo.bssid, W->alvo.i.canal, W->alvo.intervalo, &m) < 0) { W->estado = WIFI_PRONTO; anotar_erro(m); return; }
    }
    int t;
    if (W->modo == MODO_SAE) {
        if (!auth_sae()) {
            /* Transición WPA2/WPA3: si el SAE no sale y hay PMK, WPA2-PSK (un aviso en el registro). */
            wpa_par_t p2;
            if (W->pedido.tem_pmk && wpa_escolher(&W->alvo.i, false, true, &p2)) {
                klog("[WIFI] SAE no terminó (%s); se prueba WPA2-PSK\n", W->erro);
                W->par = p2;
                W->modo = MODO_WPA;
                W->erro[0] = 0;
            } else { W->estado = WIFI_PRONTO; return; }
        }
    }
    if (W->modo != MODO_SAE) {
        bool ok = false;
        for (t = 0; t < 4 && !ok && W->chip.presente; t++) {
            enviar_auth(0, 1, 0, (const uint8_t *)0, 0);
            ok = esperar_auth(0, 2, TIQUES_POR_SEGUNDO / 3);
        }
        if (ok && W->resp_auth == 13 && W->modo == MODO_WEP) {   /* sistema abierto no admitido: clave compartida */
            if (!auth_compartida()) { W->estado = WIFI_PRONTO; return; }
        } else if (!ok || W->resp_auth != 0) {
            W->estado = WIFI_PRONTO;
            anotar_erro(!ok ? "el punto de acceso no responde a la autenticación" : "el punto de acceso rechazó la autenticación");
            return;
        }
    }
    /* El suplicante, listo antes de asociarse: el mensaje 1 puede llegar en la
     * misma transferencia USB que la respuesta de asociación. */
    if (W->modo >= MODO_WPA) {
        uint8_t snonce[WPA_NONCE_TAM];
        aleatorio_bytes(snonce, sizeof snonce);
        const uint8_t *ie = W->par.wpa1 ? W->alvo.i.wpa1_ie : W->alvo.i.rsn;
        uint32_t nie = W->par.wpa1 ? W->alvo.i.nwpa1_ie : W->alvo.i.nrsn;
        wpa_sup_preparar(&W->sup, &W->par, W->modo == MODO_SAE ? W->sae.pmk : W->pedido.pmk, W->alvo.bssid, W->chip.mac, ie, nie,
                         W->par.wpa1 ? (const uint8_t *)0 : W->alvo.i.rsnxe, W->par.wpa1 ? 0 : W->alvo.i.nrsnxe,
                         W->modo == MODO_SAE ? W->sae.pmkid : (const uint8_t *)0, snonce);
        wpa_apagar(snonce, sizeof snonce);
        wpa_apagar(&W->sae, sizeof W->sae);
    }
    W->resp_assoc = -1;
    W->resp_assoc_ht = false;
    W->usar_ht = ht_possivel(&W->alvo);
    for (t = 0; t < 4 && W->resp_assoc < 0 && W->chip.presente; t++) { enviar_assoc(); escutar(TIQUES_POR_SEGUNDO / 3, &W->resp_assoc); }
    if (W->usar_ht && W->resp_assoc != 0 && W->chip.presente) {
        /* D238: la asociación con HT no salió: otra vez como b/g (como antes). La
         * estación sigue autenticada (12.3.3.3): basta con repetir la asociación. */
        char m[64];
        if (W->resp_assoc < 0) snformatar(m, sizeof m, "sin respuesta a la asociación HT");
        else snformatar(m, sizeof m, "la asociación HT se rechazó (estado %d)", W->resp_assoc);
        ht_vetar(W->alvo.bssid, m);
        W->usar_ht = false;
        W->resp_assoc = -1;
        for (t = 0; t < 4 && W->resp_assoc < 0 && W->chip.presente; t++) { enviar_assoc(); escutar(TIQUES_POR_SEGUNDO / 3, &W->resp_assoc); }
    }
    if (W->resp_assoc != 0) {
        W->estado = WIFI_PRONTO;
        char m[80];
        if (W->resp_assoc < 0) snformatar(m, sizeof m, "el punto de acceso no responde a la asociación");
        else snformatar(m, sizeof m, "el punto de acceso rechazó la asociación (estado %d)", W->resp_assoc);
        anotar_erro(m);
        return;
    }
    if (via_iwl()) {
        if (iwl_associado(W->aid, W->alvo.intervalo, (W->alvo.capacidade & 0x0020) != 0, (W->alvo.capacidade & 0x0400) != 0) < 0) {
            W->estado = WIFI_CONECTANDO;   /* para que desconectar() deshaga lo de la tarjeta */
            desconectar("la tarjeta no aceptó la asociación (ver [IWL] en el registro)", true);
            return;
        }
    } else if (W->via_pci) PCI(associado)(W->alvo.bssid, W->aid, (W->alvo.capacidade & 0x0400) != 0, (W->alvo.capacidade & 0x0020) != 0);
    else drv_associado(&W->chip, W->alvo.bssid, W->alvo.intervalo, (W->alvo.capacidade & 0x0400) != 0, (W->alvo.capacidade & 0x0020) != 0);
    /* D238: tasas HT solo si las anunciamos y el punto de acceso las aceptó
     * (su respuesta trae HT Capabilities); si no, la escalera b/g de siempre. */
    W->usar_ht = W->usar_ht && W->resp_assoc_ht;
    drv_ht(&W->chip, W->usar_ht, W->alvo.n.sgi20, W->alvo.n.mcs);
    if (W->usar_ht)
        klog("[WIFI] 802.11n: MCS 0-%d a 20 MHz, GI corto %s, WMM; empieza en MCS %u\n",
             W->alvo.n.mcs & 0x80 ? 7 : W->alvo.n.mcs & 0x40 ? 6 : W->alvo.n.mcs & 0x20 ? 5 : 4, W->chip.sgi ? "sí" : "no",
             (unsigned)(W->chip.taxa - WN_TAXA_MCS0));
    else if (W->alvo.n.ht)
        klog("[WIFI] la red es 802.11n pero se conecta como b/g (%s)\n",
             !W->ajuste_ht ? "ht 0 en " AJUSTES : ht_vetado(W->alvo.bssid) ? "falló antes con HT" :
             !W->alvo.n.wmm ? "sin WMM" : (W->modo == MODO_WEP || W->par.cifra_par == WPA_CIFRA_TKIP) ? "WEP o TKIP" :
             "el punto de acceso no la aceptó");
    W->ultima_baliza = agora();
    if (W->modo == MODO_ABERTA) { ficou_conectado(); return; }
    if (W->modo == MODO_WEP) { W->chaves_ok = true; ficou_conectado(); return; }
    if (W->estado == WIFI_CONECTANDO) W->estado = WIFI_SAUDACAO;
    if (!W->saudacao_desde) W->saudacao_desde = agora();
}

/* ------------------------------------------------------------ redes recordadas */

static int hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static int hex_ler(const char *s, int ns, uint8_t *o, int max)
{
    int n = 0;
    for (int i = 0; i + 1 < ns && n < max; i += 2) {
        int a = hexval(s[i]), b = hexval(s[i + 1]);
        if (a < 0 || b < 0) return -1;
        o[n++] = (uint8_t)(a << 4 | b);
    }
    return n;
}

/* Formato (lo escribe el programa «wifi»): una línea por red,
 *   rede <SSID en hexadecimal> <PMK en hexadecimal | aberta | -> [wep=<hex>] [pt=<hex>] [pwe=<BSSID>:<hex>]...
 * (lo de detrás de la PMK es de la D220: la clave WEP, el PT de SAE y los PWE
 * de SAE por punto de acceso). Elige la recordada que se oiga más fuerte y
 * con la que se pueda conectar. */
static void ler_extras(const char *l, int nl, pedido_wifi_t *p)
{
    for (int i = 0; i < nl;) {
        while (i < nl && l[i] == ' ') i++;
        int f = i;
        while (f < nl && l[f] != ' ') f++;
        const char *t = l + i;
        int nt = f - i;
        if (nt > 4 && !memcmp(t, "wep=", 4)) {
            int n = hex_ler(t + 4, nt - 4, p->wep, 13);
            if (n == 5 || n == 13) p->nwep = (unsigned char)n;
        } else if (nt == 3 + 128 && !memcmp(t, "pt=", 3)) {
            if (hex_ler(t + 3, 128, p->pt, 64) == 64) p->tem_pt = 1;
        } else if (nt == 4 + 12 + 1 + 128 && !memcmp(t, "pwe=", 4) && t[16] == ':' && p->npwe < WIFI_MAX_PWE) {
            pwe_wifi_t *w = &p->pwe[p->npwe];
            if (hex_ler(t + 4, 12, w->bssid, 6) == 6 && hex_ler(t + 17, 128, w->pwe, 64) == 64) p->npwe++;
        }
        i = f;
    }
}

/* D354: las redes recordadas son de cada usuario (su /home/.config/wifi.conf, que con varias cuentas
 * está en /home/<nombre>): se lee la de la sesión local. D371: si esa cuenta no tiene, ninguna (antes se
 * usaba la de sagui: otra cuenta se conectaba sola con las redes y las claves de sagui). Con la sesión
 * de sagui (o detrás de la pantalla de inicio de sesión) la ruta es CONFIG, como siempre. */
static const char *ruta_config(char *buf, size_t n)
{
    permisos_sessao_caminho(buf, n, "/.config/wifi.conf");
    return buf;
}

/* D604: «if=<MAC en hex>» detrás de la PMK liga la red a un adaptador (NULL = vale para cualquiera). */
static bool ligada_a(const char *l, int nl, uint8_t mac[6])
{
    for (int i = 0; i + 3 + 12 <= nl; i++)
        if ((i == 0 || l[i - 1] == ' ') && !memcmp(l + i, "if=", 3) && hex_ler(l + i + 3, 12, mac, 6) == 6) return true;
    return false;
}

/* D604: ¿otro adaptador está ya conectado (o conectándose) a esta red? Entonces una red recordada que
 * vale para cualquiera no se repite en este: la red es una, el adaptador también. */
static bool outro_na_rede(const wifi_ad_t *W, const char *ssid)
{
    int n = (int)txt_tamanho(ssid);
    for (int i = 0; i < WIFI_MAX_AD; i++) {
        const wifi_ad_t *a = ads[i];
        if (!a || a == W || !a->usado || a->estado < WIFI_CONECTANDO || a->estado > WIFI_CONECTADO) continue;
        if (a->alvo.i.nssid == n && !memcmp(a->alvo.i.ssid, ssid, (uint32_t)n)) return true;
    }
    return false;
}

static int adaptadores_presentes(void)
{
    int n = 0;
    for (int i = 0; i < WIFI_MAX_AD; i++) if (ads[i] && ads[i]->usado && ads[i]->estado != WIFI_SEM_PINCHO) n++;
    return n;
}

static bool escolher_recordada(void)
{
    wifi_ad_t *const W = wa_atual();
    uint8_t *txt;
    uint32_t tam;
    char rc[96];
    if (vfs_ler_inteiro(ruta_config(rc, sizeof rc), &txt, &tam) < 0) return false;
    /* D604: los adaptadores con los que la persona ya se conectó («adaptador <MAC>», lo escribe «wifi»). */
    bool ha_lista = false, conhecido = false;
    for (uint32_t i = 0; i < tam;) {
        uint32_t f = i;
        while (f < tam && txt[f] != '\n') f++;
        const char *l = (const char *)txt + i;
        uint8_t m[6];
        if (f - i >= 10 + 12 && !memcmp(l, "adaptador ", 10)) {
            ha_lista = true;
            if (hex_ler(l + 10, 12, m, 6) == 6 && !memcmp(m, W->chip.mac, 6)) conhecido = true;
        }
        i = f + 1;
    }
    int presentes = adaptadores_presentes();
    bool achou = false;
    int melhor_rssi = -200;
    for (uint32_t i = 0; i < tam;) {
        uint32_t f = i;
        while (f < tam && txt[f] != '\n') f++;
        const char *l = (const char *)txt + i;
        int nl = (int)(f - i);
        if (nl > 6 && !memcmp(l, "rede ", 5)) {
            int a = 5, b = a;
            while (b < nl && l[b] != ' ') b++;
            pedido_wifi_t p;
            memset(&p, 0, sizeof p);
            int ns = hex_ler(l + a, b - a, (uint8_t *)p.ssid, 32);
            if (ns > 0) {
                p.ssid[ns] = 0;
                const char *pm = l + b + 1;
                int npm = nl - b - 1;
                if (npm >= 64 && hex_ler(pm, 64, p.pmk, 32) == 32) p.tem_pmk = 1;
                int c = b + 1;
                while (c < nl && l[c] != ' ') c++;
                ler_extras(l + c, nl - c, &p);
                uint8_t mac_if[6];
                bool ligada = ligada_a(l + c, nl - c, mac_if);
                int k = melhor(p.ssid);
                bool aberta = k >= 0 && W->redes[k].i.seguranca == WPA_SEG_ABERTA;
                if (k >= 0 && W->redes[k].rssi > melhor_rssi && credenciais_servem(&W->redes[k], &p) &&
                    wm_perfil_serve(ligada ? mac_if : (const uint8_t *)0, W->chip.mac, aberta, conhecido, ha_lista, presentes,
                                    outro_na_rede(W, p.ssid))) {
                    melhor_rssi = W->redes[k].rssi;
                    W->pedido = p;
                    achou = true;
                }
                wpa_apagar(&p, sizeof p);
            }
        }
        i = f + 1;
    }
    wpa_apagar(txt, tam);
    kfree(txt);
    return achou;
}

/* ------------------------------------------------------------ cambio de modo (CD virtual) */

/* Las órdenes de StandardEject de usb_modeswitch: PREVENT ALLOW MEDIUM
 * REMOVAL (permitir) y START STOP UNIT con expulsión, en los LUN 0 y 1, por
 * el protocolo Bulk-Only (CBW de 31 bytes y CSW de 13). */
static void trocar_modo(usb_disp_t *d)
{
    static const uint8_t cdb[4][6] = { { 0x1E, 0, 0, 0, 0, 0 }, { 0x1B, 0, 0, 0, 0x02, 0 },
                                       { 0x1E, 0, 0, 0, 0, 0 }, { 0x1B, 0, 0, 0, 0x02, 0 } };
    klog("[WIFI] %04x:%04x es el CD virtual del pincho: orden de expulsion (como usb_modeswitch)\n",
         d->id_fabricante, d->id_produto);
    if (!d->ep_entrada || !d->ep_saida) return;
    for (int i = 0; i < 4; i++) {
        uint8_t cbw[31];
        memset(cbw, 0, sizeof cbw);
        cbw[0] = 'U'; cbw[1] = 'S'; cbw[2] = 'B'; cbw[3] = 'C';
        cbw[4] = (uint8_t)(0x21 + i); cbw[5] = 0x43; cbw[6] = 0x65; cbw[7] = 0x87;
        cbw[13] = (uint8_t)(i / 2);   /* LUN */
        cbw[14] = 6;
        memcpy(cbw + 15, cdb[i], 6);
        if (usb_bulk(d, false, cbw, sizeof cbw) < 0) break;
        uint8_t csw[13];
        if (usb_bulk(d, true, csw, sizeof csw) < 0) break;
    }
}

/* ------------------------------------------------------------ la tarea */

/* Da de alta wlan0 en la pila IP (la usan los dos chips). */
static void registrar_placa(const char *nome, const char *descricao, uint16_t vid, uint16_t pid)
{
    wifi_ad_t *const W = wa_atual();
    memset(&W->placa_wifi, 0, sizeof W->placa_wifi);
    W->placa_wifi.nome = nome;
    W->placa_wifi.descricao = descricao;
    memcpy(W->placa_wifi.mac, W->chip.mac, 6);
    if (via_iwl()) W->placa_wifi.pci = iwl_info()->pci;   /* D516: bus, dispositivo y función (ip ya no dice «USB» ni «Sin driver») */
    W->placa_wifi.pci.fabricante = vid;
    W->placa_wifi.pci.modelo = pid;
    W->placa_wifi.irq = -1;
    W->placa_wifi.enviar = wl_enviar_h[W->idx];
    W->placa_wifi.receber = wl_receber_h[W->idx];
    W->placa_wifi.cabo = wl_cabo_h[W->idx];
    W->placa_wifi.atender = wl_atender;
    if (via_iwl() && !iwl_de_serie(pid)) {   /* D516 (U7411): la AX201, experimental, con su diagnóstico en «ifconfig» */
        W->placa_wifi.experimental = true;
        W->placa_wifi.diagnostico = iwl_diagnostico;
    }
    rede_wifi_registrar_n(W->idx, &W->placa_wifi);
}

/* D280: la Atheros AR9485 integrada (PCIe). Sin firmware ni eFuse: todo el inicio es ar9485_iniciar. */
static void arrancar_ar9485(void)
{
    wifi_ad_t *const W = wa_atual();
    W->estado = WIFI_INICIANDO;
    W->erro[0] = 0;
    W->nome_chip[0] = 0;
    W->chip.fw_versao[0] = 0;
    ler_ajustes();
    PCI(cifra_hw)(W->ajuste_cifra_hw);
    const char *motivo = "";
    if (W->pci_5008 ? ar5008_iniciar(&motivo) < 0 : ar9485_iniciar(&motivo) < 0) {
        W->estado = WIFI_FALHOU;
        anotar_erro(motivo);
        klog("[WIFI] %s: no arranca: %s\n", W->pci_5008 ? ar5008_nome() : "AR9485", motivo);
        return;
    }
    const ar9485_t *a = PCI(info)();
    if (W->pci_5008) snformatar(W->nome_chip, sizeof W->nome_chip, "Atheros %s (revisión %u, experimental)", ar5008_nome(), (unsigned)a->mac_rev);
    else snformatar(W->nome_chip, sizeof W->nome_chip, "Atheros AR9485 (revisión %u)", (unsigned)a->mac_rev);
    chip_sincronizar();
    klog("[WIFI] %s, MAC %02x:%02x:%02x:%02x:%02x:%02x (ROM), CCMP por %s\n", W->nome_chip, W->chip.mac[0], W->chip.mac[1], W->chip.mac[2],
         W->chip.mac[3], W->chip.mac[4], W->chip.mac[5], a->cifra_hw ? "hardware" : "software");
    W->estado = WIFI_PRONTO;
    if (W->pci_5008) registrar_placa("ar5008", "Atheros AR5008/AR9002 (Wi-Fi PCIe, experimental)", 0x168C, 0x002B);
    else registrar_placa("ar9485", "Atheros AR9485 (Wi-Fi PCIe)", 0x168C, 0x0032);
}

/* D516: Intel AX201/AX210. Fase A: arranca la tarjeta, carga el firmware, lee la NVM y la vuelve a parar.
 * Solo si el mantenedor lo pide con «iwlwifi 1» en el fichero de ajustes; si no, ni se toca. Todavia no
 * busca redes (fase B): el estado queda en «falló» con el resultado de la fase A en el texto del error. */
/* D516: «iwlwifi detalle» (una línea aparte en el fichero de ajustes) pone en el registro cada orden al firmware
 * de la Intel con sus bytes y su respuesta. Aparte de ler_ajustes, que es del camino del RTL8188EU (h604). */
static bool iwl_sondeo;   /* «iwlwifi sondeo»: sin MSI (como antes del 2026-12-04) */
/* «iwlwifi_msi 1» / «iwlwifi_ht 1»: MSI y 802.11n en una Intel sin confirmar (la AX201); las confirmadas, siempre. */
static bool iwl_msi_pedido, iwl_ht_pedido;

static bool ler_detalhe_iwl(const char *arq)
{
    uint8_t *txt;
    uint32_t tam;
    bool sim = false, sem_lq = false, apagada = false;
    uint8_t ant = 0;
    iwl_sondeo = iwl_msi_pedido = iwl_ht_pedido = false;
    if (vfs_existe_arquivo(arq) && vfs_ler_inteiro(arq, &txt, &tam) >= 0) {
        for (uint32_t i = 0; i < tam;) {
            uint32_t f = i;
            while (f < tam && txt[f] != '\n') f++;
            uint32_t nl = f - i;
            while (nl && (txt[i + nl - 1] == '\r' || txt[i + nl - 1] == ' ')) nl--;
            if (nl == 15 && !memcmp(txt + i, "iwlwifi detalle", 15)) sim = true;
            if (nl == 14 && !memcmp(txt + i, "iwlwifi sondeo", 14)) iwl_sondeo = true;
            if (nl == 13 && !memcmp(txt + i, "iwlwifi_msi 1", 13)) iwl_msi_pedido = true;
            if (nl == 12 && !memcmp(txt + i, "iwlwifi_ht 1", 12)) iwl_ht_pedido = true;
            if (nl == 12 && !memcmp(txt + i, "iwlwifi_lq 0", 12)) sem_lq = true;   /* D612: la 7265 con la tasa fija */
            if (nl == 9 && !memcmp(txt + i, "iwlwifi 0", 9)) apagada = true;       /* D612: apaga también las confirmadas */
            if (nl == 13 && !memcmp(txt + i, "iwlwifi_ant ", 12) && txt[i + 12] >= '1' && txt[i + 12] <= '3')
                ant = (uint8_t)(txt[i + 12] - '0');                                /* D516 (U7411): solo esas antenas */
            i = f + 1;
        }
        kfree(txt);
    }
    iwl_registro_detalhado(sim);
    iwl_antenas(ant);
    if (ant) klog("[WIFI] Intel iwlwifi: solo la antena %s («iwlwifi_ant %u»)\n", ant == 1 ? "A" : ant == 2 ? "B" : "A y la B", ant);
    iwl_lq_permitir(!sem_lq);
    if (sem_lq) klog("[WIFI] Intel iwlwifi: sin LQ_CMD en la 7265 («iwlwifi_lq 0»): datos a 12 Mb/s fijos\n");
    if (sim) klog("[WIFI] Intel iwlwifi: registro detallado de cada orden («iwlwifi detalle»)\n");
    return apagada;
}

/* D516: la interrupción (MSI) de la Intel despierta a las tareas Wi-Fi; la suya atiende la tarjeta. */
static void iwl_acordar_tarefa(void) { acordar(&canal_tarefa); }

static void arrancar_iwl(void)
{
    wifi_ad_t *const W = wa_atual();
    W->estado = WIFI_INICIANDO;
    W->erro[0] = 0;
    const iwl_info_t *i = iwl_info();
    bool confirmada = iwl_confirmada(i->pci.modelo);   /* D612: la 7265, probada en el 745 G3 */
    snformatar(W->nome_chip, sizeof W->nome_chip, "Intel %04x:%04x (iwlwifi%s)", i->pci.fabricante, i->pci.modelo,
               iwl_de_serie(i->pci.modelo) ? "" : ", experimental");
    ler_ajustes();
    const char *arq = conf_sistema_separada() ? "/etc/wifi-desempenho.conf" : AJUSTES;
    bool apagada = ler_detalhe_iwl(arq);
    W->iwl_ht = confirmada || iwl_ht_pedido;
    if (apagada) W->ajuste_iwlwifi = 0;
    else if (iwl_de_serie(i->pci.modelo) && !W->ajuste_iwlwifi) W->ajuste_iwlwifi = 3;   /* de serie: buscar y conectar sin pedirlo */
    W->iwl_ajuste_espera = false;
    if (!W->ajuste_iwlwifi) {
        char m[200];
        bool existe = vfs_existe_arquivo(arq);
        if (apagada) snformatar(m, sizeof m, "Intel iwlwifi: apagada con «iwlwifi 0» en %s", arq);
        else snformatar(m, sizeof m, "Intel iwlwifi: driver experimental apagado; para probarlo, «iwlwifi 3» (o 1/2 para depurar) "
                        "en %s%s (D516)", arq, existe ? "" : ", que aún no existe");
        klog("[WIFI] %s\n", m);
        W->estado = WIFI_FALHOU;
        /* W->erro mide 80 bytes (y la ruta no cabía: en el U7411 se veía «... en /home»): uno corto. */
        txt_copia_n(W->erro, apagada ? "Intel apagada («iwlwifi 0» en wifi-desempenho.conf)"
                                     : "Intel apagada (experimental): «iwlwifi 3» en wifi-desempenho.conf", sizeof W->erro);
        /* D516 (U7411, 2026-12-20): sin el fichero puede que aún no se haya montado su partición (raíz en un pincho
         * USB: la tarea arranca la Intel antes de montar /sistema/conf y /home, y se leía la ruta de /home/.config).
         * Se vuelve a mirar cada segundo durante 2 minutos; si aparece, se arranca otra vez con lo que diga. */
        if (!apagada && !existe) {
            W->iwl_ajuste_espera = true;
            W->iwl_ajuste_ate = agora() + 120 * TIQUES_POR_SEGUNDO;
            W->iwl_ajuste_prox = agora() + TIQUES_POR_SEGUNDO;
        }
        return;
    }
#ifdef SAGUI_SEM_FIRMWARE
    W->estado = WIFI_SEM_FIRMWARE;
    anotar_erro("esta compilación no lleva firmware (SEM_FIRMWARE=1): la Intel no se puede usar");
    return;
#else
    if (confirmada) klog("[WIFI] Intel iwlwifi: tarjeta confirmada en hardware real (D612): fase %c\n", "?ABC"[W->ajuste_iwlwifi]);
    else klog("[WIFI] Intel iwlwifi: fase %c pedida en %s (D516, EXPERIMENTAL)\n", "?ABC"[W->ajuste_iwlwifi], arq);
    const char *motivo = "";
    if (iwl_iniciar(W->ajuste_iwlwifi >= 2, &motivo) < 0) {
        char m[160];
        snformatar(m, sizeof m, "Intel iwlwifi, fase %c: %s (paso «%s»)", i->arrancou ? 'B' : 'A', motivo, i->passo ? i->passo : "?");
        if (i->arrancou) memcpy(W->chip.mac, i->mac, 6);   /* la fase A sí leyó la NVM */
        W->estado = txt_compara_n(motivo, "falta el firmware", 17) == 0 ? WIFI_SEM_FIRMWARE : WIFI_FALHOU;
        anotar_erro(m);
        return;
    }
    snformatar(W->nome_chip, sizeof W->nome_chip, "%s", i->var.nome);
    memcpy(W->chip.mac, i->mac, 6);
    if (W->ajuste_iwlwifi >= 2) {   /* fase B: lista para «wifi buscar»; fase C: también para conectar */
        klog("[WIFI] %s: firmware %s, MAC %02x:%02x:%02x:%02x:%02x:%02x; lista para %s (fase %c, D516)\n", W->nome_chip, i->fw_versao,
             i->mac[0], i->mac[1], i->mac[2], i->mac[3], i->mac[4], i->mac[5], W->ajuste_iwlwifi >= 3 ? "buscar y conectar" : "buscar",
             W->ajuste_iwlwifi >= 3 ? 'C' : 'B');
        W->estado = WIFI_PRONTO;
        /* MSI: sin esperar al próximo tic. De serie solo en las confirmadas (la 7265 se midió con él); en las demás (la
         * AX201, sin probar con MSI ni HT en el U7411), con «iwlwifi_msi 1». «iwlwifi sondeo» lo apaga siempre. */
        if (!iwl_sondeo && (confirmada || iwl_msi_pedido)) iwl_irq_ligar(iwl_acordar_tarefa);
        else klog("[WIFI] Intel iwlwifi: sin MSI (%s): sondeo cada tic\n", iwl_sondeo ? "«iwlwifi sondeo»" : "sin confirmar; «iwlwifi_msi 1» lo enciende");
        if (!W->iwl_ht) klog("[WIFI] Intel iwlwifi: sin 802.11n (sin confirmar; «iwlwifi_ht 1» lo enciende): b/g\n");
        /* Fase C: la interfaz wlanN en la pila IP (DHCP, rutas), como los demás adaptadores al quedar listos. Faltaba:
         * en el U7411 «ifconfig wlan1» decía «no existe» y, aunque se asociara, no habría habido DHCP. */
        if (W->ajuste_iwlwifi >= 3) registrar_placa("iwlwifi", W->nome_chip, i->pci.fabricante, i->pci.modelo);
        return;
    }
    char m[160];
    snformatar(m, sizeof m, "fase A bien: firmware %s, MAC %02x:%02x:%02x:%02x:%02x:%02x; buscar redes llega en la fase B (D516)",
               i->fw_versao, i->mac[0], i->mac[1], i->mac[2], i->mac[3], i->mac[4], i->mac[5]);
    klog("[WIFI] %s: %s\n", W->nome_chip, m);
    W->estado = WIFI_FALHOU;   /* sin búsqueda todavía: que nada intente usarla */
    anotar_erro(m);
#endif
}

static void arrancar_chip(void)
{
    wifi_ad_t *const W = wa_atual();
    if (W->via_pci && W->pci_iwl) { arrancar_iwl(); return; }
    if (W->via_pci) { arrancar_ar9485(); return; }
    W->estado = WIFI_INICIANDO;
    W->erro[0] = 0;
    const char *motivo;
    W->chip.erros_usb = 0;
    int fam = W->chip.familia;
    if (fam == WUSB_AIC8800) {
        snformatar(W->nome_chip, sizeof W->nome_chip, "Aicsemi AIC8800D80 (experimental)");
        int r = aic8800_iniciar(&W->chip, &motivo);
        if (r < 0) { W->estado = WIFI_FALHOU; anotar_erro(motivo); return; }
        if (r == 1) {   /* el firmware está arrancando: el pincho se va y vuelve como a69c:8d81 */
            txt_copia_n(W->erro, "firmware cargado: esperando a que el pincho vuelva como a69c:8d81", sizeof W->erro);
            return;
        }
        aic8800_receber(&W->chip, aic_eth, aic_ind);   /* deja puestos los avisos */
        klog("[WIFI] %s, MAC %02x:%02x:%02x:%02x:%02x:%02x; EXPERIMENTAL: sin probar en hardware (D499)\n", W->nome_chip,
             W->chip.mac[0], W->chip.mac[1], W->chip.mac[2], W->chip.mac[3], W->chip.mac[4], W->chip.mac[5]);
        W->estado = WIFI_PRONTO;
        registrar_placa("aic8800", "Aicsemi AIC8800D80 (Wi-Fi 6 USB, experimental)", W->chip.vid, W->chip.pid);
        return;
    }
    int le = fam == WUSB_RT2870 ? rt28_ler_efuse(&W->chip, &motivo) : r88e_ler_efuse(&W->chip, &motivo);
    if (le < 0) { W->estado = WIFI_FALHOU; anotar_erro(motivo); return; }
    if (fam == WUSB_RTL8192CU)
        snformatar(W->nome_chip, sizeof W->nome_chip, "Realtek RTL81%s2CU (experimental)", W->chip.c_c2t2r ? "9" : "8");
    else if (fam == WUSB_RT2870)
        snformatar(W->nome_chip, sizeof W->nome_chip, "Ralink RT%x (experimental)", (unsigned)W->chip.rt_mac_ver);
    else
        snformatar(W->nome_chip, sizeof W->nome_chip, "Realtek RTL8188%s (versión %x)", W->chip.etv ? "ETV" : "EUS",
                   (W->chip.sys_cfg >> 12) & 0xF);
    klog("[WIFI] %s, MAC %02x:%02x:%02x:%02x:%02x:%02x (%s)%s\n", W->nome_chip, W->chip.mac[0], W->chip.mac[1], W->chip.mac[2],
         W->chip.mac[3], W->chip.mac[4], W->chip.mac[5], fam == WUSB_RT2870 ? "EEPROM/eFuse" : "eFuse",
         wusb_experimental(fam) ? "; EXPERIMENTAL: sin probar en hardware (D409)" : "");
#ifdef SAGUI_SEM_FIRMWARE
    W->estado = WIFI_SEM_FIRMWARE;
    anotar_erro("esta compilación no lleva firmware (SEM_FIRMWARE=1): el Wi-Fi no se puede usar");
    return;
#else
    uint8_t *fw;
    uint32_t nfw;
    snformatar(W->ruta_fw, sizeof W->ruta_fw, DIR_FIRMWARE "%s", fam == WUSB_RT2870 ? rt28_nome_firmware(&W->chip) : r88e_nome_firmware(&W->chip));
    if (vfs_ler_inteiro(W->ruta_fw, &fw, &nfw) < 0) {
        W->estado = WIFI_SEM_FIRMWARE;
        char m[80];
        snformatar(m, sizeof m, "falta el firmware %s", W->ruta_fw);
        anotar_erro(m);
        return;
    }
    ler_ajustes();
    W->chip.usar_filas = W->ajuste_filas;
    int r = fam == WUSB_RT2870 ? rt28_iniciar(&W->chip, fw, nfw, &motivo) : r88e_iniciar(&W->chip, fw, nfw, &motivo);
    kfree(fw);
    if (r < 0) { W->estado = WIFI_FALHOU; anotar_erro(motivo); return; }
    klog("[WIFI] firmware %s cargado; chip listo (%u errores USB)\n", W->chip.fw_versao, W->chip.erros_usb);
    W->estado = WIFI_PRONTO;
    registrar_placa(fam == WUSB_RTL8192CU ? "rtl8192cu" : fam == WUSB_RT2870 ? "rt2870" : "rtl8188eu",
                    fam == WUSB_RTL8192CU ? "Realtek RTL8188CU/8192CU (Wi-Fi USB, experimental)" :
                    fam == WUSB_RT2870 ? "Ralink RT2870/RT3070/RT5370 (Wi-Fi USB, experimental)" : "Realtek RTL8188EU (Wi-Fi USB)",
                    W->chip.vid, W->chip.pid);
#endif
}

/* El firmware faltaba porque la raíz real aún no estaba montada (el pincho se reconoce antes que /):
 * se anota la generación de montajes y se reintenta cuando cambie (nota en D409). */
static uint32_t geracao_montagens(void)
{
    montagem_t *m = montagem_da_raiz();
    return m ? m->geracao : 0;
}

static void arrancar_chip_com_reintento(wifi_ad_t *W)
{
    arrancar_chip();
    W->fw_faltou = W->estado == WIFI_SEM_FIRMWARE
#ifdef SAGUI_SEM_FIRMWARE
                && false   /* compilación sin firmware: no hay nada que esperar */
#endif
        ;
    W->fw_geracao = geracao_montagens();
}

static void tarefa_wifi(void *arg)
{
    wifi_ad_t *const W = arg;   /* D604: cada tarea, su adaptador; wa_atual() lo encuentra por la tarea */
    W->tarefa = processo_atual();
    uint32_t proxima_auto = 0;
    uint32_t transf_vistas = 0, transf_em = 0;
    usb_avisar_fila(&canal_tarefa);   /* D238: la IRQ del xHCI despierta a la tarea */
    for (;;) {
        if (W->disp_novo || W->pci_novo) {
            bool i0 = int_salva_desliga();
            if (W->pci_novo) {
                W->via_pci = true;
                W->chip.d = (usb_disp_t *)0;
                W->pci_novo = false;
            } else {
                W->via_pci = false;
                W->chip.d = W->disp_novo;
                W->disp_novo = (usb_disp_t *)0;
            }
            W->chip.presente = true;
            int_restaura(i0);
            W->chip.rx_h = -1;
            W->nredes = 0;
            arrancar_chip_com_reintento(W);
            proxima_auto = agora() + TIQUES_POR_SEGUNDO;
        }
        if (!W->chip.presente && !W->disp_novo && !W->pci_novo) W->estado = WIFI_SEM_PINCHO;   /* se retiró a mitad del inicio */
        if (W->chip.presente && W->fw_faltou && W->estado == WIFI_SEM_FIRMWARE && geracao_montagens() != W->fw_geracao) {
            /* se montó la raíz real: el firmware puede estar ya en /lib/firmware */
            klog("[WIFI] se montó la raíz: se reintenta cargar el firmware\n");
            W->nredes = 0;
            arrancar_chip_com_reintento(W);
            proxima_auto = agora() + TIQUES_POR_SEGUNDO;
        }
        if (W->chip.presente && W->iwl_ajuste_espera && W->estado == WIFI_FALHOU && passou(W->iwl_ajuste_prox)) {
            /* D516: la Intel quedó apagada sin fichero de ajustes; ¿ya se ve (se montó /sistema/conf o /home)? */
            W->iwl_ajuste_prox = agora() + TIQUES_POR_SEGUNDO;
            const char *arq = conf_sistema_separada() ? "/etc/wifi-desempenho.conf" : AJUSTES;
            if (vfs_existe_arquivo(arq)) {
                klog("[WIFI] Intel iwlwifi: aparece %s (montado después del arranque de la tarea): se lee otra vez\n", arq);
                W->iwl_ajuste_espera = false;
                W->nredes = 0;
                arrancar_chip_com_reintento(W);
                proxima_auto = agora() + TIQUES_POR_SEGUNDO;
            } else if (passou(W->iwl_ajuste_ate)) {
                W->iwl_ajuste_espera = false;
                klog("[WIFI] Intel iwlwifi: sin fichero de ajustes tras 2 minutos (%s): se queda apagada\n", arq);
            }
        }
        if (!W->chip.presente || W->estado == WIFI_FALHOU || W->estado == WIFI_SEM_FIRMWARE || W->estado == WIFI_SEM_PINCHO) {
            dormir_tiques(TIQUES_POR_SEGUNDO / 2);
            continue;
        }
        if (W->pedido_desconectar) {
            W->pedido_desconectar = false;
            W->auto_conectar = false;
            desconectar((const char *)0, true);
        }
        if (W->pedido_busca) { W->pedido_busca = false; buscar((const pedido_wifi_t *)0); }
        if (W->pedido_conectar) {
            W->pedido_conectar = false;
            if (W->estado != WIFI_PRONTO) desconectar((const char *)0, true);
            conectar();
        }
        /* Lo que la pila IP dejó para mandar. */
        while (W->tx_qtd && W->estado == WIFI_CONECTADO) {
            bool i0 = int_salva_desliga();
            quadro_eth_t *f = &W->fila_tx[W->tx_ini];
            uint32_t n = f->n;
            memcpy(W->tx_q, f->q, n);
            W->tx_ini = (W->tx_ini + 1) % FILA;
            W->tx_qtd--;
            int_restaura(i0);
            enviar_dados(W->tx_q, n, false);
            W->tx_bytes += n;
        }
        /* D238: todo lo que haya llegado (con la cola, varias transferencias). */
        int r = 0;
        for (int k = 0; k < 2 * USB_FILA_MAX; k++) {
            int x = drv_receber(&W->chip, chegou);
            if (x <= 0) break;
            r += x;
        }
        if (W->chip.rx_transf != transf_vistas) { transf_vistas = W->chip.rx_transf; transf_em = agora(); }
        else if (W->chip.rx_fila && W->estado == WIFI_CONECTADO && passou(transf_em + 5 * TIQUES_POR_SEGUNDO)) {
            /* Conectado y 5 s sin nada del USB (las balizas llegan 10 veces por
             * segundo): la cola se ha quedado parada. Una lectura cada vez. */
            klog("[WIFI] la cola de recepción no trae nada desde hace 5 s: una lectura cada vez (D215)\n");
            drv_rx_simples(&W->chip);
            transf_em = agora();
        }
        if (W->estado == WIFI_CONECTADO && passou(W->marca_em + 10 * TIQUES_POR_SEGUNDO)) {
            /* D238: cada 10 s con tráfico, una línea para medir desde el registro serie. */
            uint32_t drx = W->rx_bytes - W->marca_rx_bytes, dtx = W->tx_bytes - W->marca_tx_bytes;
            if (drx + dtx >= 64 * 1024) {
                uint32_t vrx, vtx;
                drv_em_voo(&W->chip, &vrx, &vtx);
                uint16_t td = wn_taxa_dec(W->chip.taxa, W->chip.sgi && W->chip.taxa >= WN_TAXA_MCS0);
                klog("[WIFI] rx %u KB/s, tx %u KB/s; tasa %u,%u Mb/s%s; USB rx %u (cola %u, en vuelo %u, hasta %u tramas), "
                     "tx %u (en vuelo %u, llena %u)\n", drx / 10240, dtx / 10240, td / 10, td % 10,
                     W->chip.ht ? " (HT)" : "", W->chip.rx_transf, W->chip.rx_fila, vrx, W->chip.rx.max_por_transf, W->chip.tx_transf,
                     vtx, W->chip.tx_cheia);
            }
            W->marca_rx_bytes = W->rx_bytes;
            W->marca_tx_bytes = W->tx_bytes;
            W->marca_em = agora();
        }
        if (W->estado == WIFI_SAUDACAO && passou(W->saudacao_desde + 8 * TIQUES_POR_SEGUNDO)) {
            if (W->chip.ht) {
                /* D238: con HT puede ser cosa de la HT (QoS, tasas): se veta para
                 * esta red y se prueba otra vez como b/g antes de culpar a la contraseña. */
                ht_vetar(W->alvo.bssid, "el saludo de WPA no terminó con HT");
                desconectar("el saludo de WPA no terminó con 802.11n: se prueba como b/g", true);
                proxima_auto = agora() + TIQUES_POR_SEGUNDO;
            } else {
                desconectar("la contraseña no es correcta (el saludo de WPA no terminó)", true);
                W->auto_conectar = false;
            }
        }
        if (W->saq_ativa && W->estado == WIFI_CONECTADO) {   /* consulta SA de la 802.11w */
            if (passou(W->saq_ate)) {
                W->saq_ativa = false;
                desconectar("el punto de acceso no confirmó la conexión (consulta SA de la 802.11w)", false);
                proxima_auto = agora() + 2 * TIQUES_POR_SEGUNDO;
            } else if (passou(W->saq_reenvio)) {
                W->saq_reenvio = W->saq_ate + TIQUES_POR_SEGUNDO;
                enviar_sa_query(0, W->saq_id);
            }
        }
        if (W->estado == WIFI_CONECTADO && !via_aic() && passou(W->ultima_baliza + 10 * TIQUES_POR_SEGUNDO)) {   /* D499: el AIC avisa él */
            desconectar("se perdió la señal del punto de acceso", false);
            proxima_auto = agora() + 2 * TIQUES_POR_SEGUNDO;
        }
        if (W->estado != WIFI_CONECTADO) { W->marca_em = agora(); W->marca_rx_bytes = W->rx_bytes; W->marca_tx_bytes = W->tx_bytes; }
        if (W->estado == WIFI_PRONTO && W->auto_conectar && (!via_iwl() || W->ajuste_iwlwifi >= 3) && passou(proxima_auto)) {   /* D516 */
            proxima_auto = agora() + 30 * TIQUES_POR_SEGUNDO;
            bool i0 = int_salva_desliga();
            bool havia = W->pedido.ssid[0] != 0;
            int_restaura(i0);
            if (!havia) {   /* sin una red pedida en esta sesión: las recordadas */
                char rc[96];
                if (!vfs_existe_arquivo(ruta_config(rc, sizeof rc))) continue;
                buscar((const pedido_wifi_t *)0);
                if (escolher_recordada()) conectar();
            } else conectar();
        }
        if (r <= 0 && !W->tx_qtd) dormir_tiques(1);
    }
}

/* ------------------------------------------------------------ huecos (D604) */

/* Un hueco nuevo: el estado de un adaptador, sus colas y lo que empieza encendido. NULL = sin memoria. */
static wifi_ad_t *wa_criar(int idx)
{
    wifi_ad_t *W = kmalloc(sizeof *W);
    quadro_eth_t *ft = kmalloc(FILA * sizeof(quadro_eth_t)), *fr = kmalloc(FILA_RX * sizeof(quadro_eth_t));
    if (!W || !ft || !fr) {
        if (W) kfree(W);
        if (ft) kfree(ft);
        if (fr) kfree(fr);
        klog("[WIFI] sin memoria para el estado de otro adaptador\n");
        return (wifi_ad_t *)0;
    }
    memset(W, 0, sizeof *W);
    W->idx = idx;
    W->chip.rx_h = -1;
    W->estado = WIFI_SEM_PINCHO;
    W->auto_conectar = true;
    W->sinal = -100;
    W->ajuste_ht = W->ajuste_filas = true;
    W->resp_auth = W->resp_assoc = -1;
    W->fila_tx = ft;
    W->fila_rx = fr;
    return W;
}

/* El hueco para un adaptador del driver «grupo» (con las interrupciones apagadas). NULL = ya hay uno de
 * ese driver (sus funciones no llevan contexto) o no queda hueco; «*motivo» dice cuál. */
static wifi_ad_t *wa_hueco(uint8_t grupo, const char **motivo)
{
    wm_hueco_t h[WIFI_MAX_AD];
    for (int i = 0; i < WIFI_MAX_AD; i++) {
        h[i].criado = ads[i] != (wifi_ad_t *)0;
        h[i].usado = ads[i] && ads[i]->usado;
        h[i].grupo = ads[i] ? ads[i]->grupo : 0;
    }
    int k = wm_escolher(h, WIFI_MAX_AD, grupo);
    if (k == WM_YA_HAY) { *motivo = "ya hay otro adaptador con este driver: este no se usa"; return (wifi_ad_t *)0; }
    if (k < 0) { *motivo = "no queda hueco para otro adaptador Wi-Fi"; return (wifi_ad_t *)0; }
    if (!ads[k]) ads[k] = wa_criar(k);
    if (!ads[k]) { *motivo = "sin memoria para otro adaptador"; return (wifi_ad_t *)0; }
    wifi_ad_t *W = ads[k];
    W->usado = true;
    W->grupo = grupo;
    return W;
}

static void wa_ligar_tarefa(wifi_ad_t *W)
{
    if (W->tarefa_criada) return;
    W->tarefa_criada = true;
    static const char *const nomes[WIFI_MAX_AD] = { "wifi", "wifi1", "wifi2", "wifi3" };
    tarefa_kernel(nomes[W->idx], tarefa_wifi, W);
}

/* El principal: el que usan las órdenes sin «-i» y la bandeja. Primero el conectado, luego el que está
 * listo, luego la métrica de su interfaz (la de Configuración > Red) y, a igualdad, el hueco menor. */
static wifi_ad_t *wa_principal(void)
{
    wm_cand_t c[WIFI_MAX_AD];
    for (int i = 0; i < WIFI_MAX_AD; i++) {
        wifi_ad_t *a = ads[i];
        memset(&c[i], 0, sizeof c[i]);
        if (!a || !a->usado || a->estado == WIFI_SEM_PINCHO) continue;
        c[i].presente = true;
        c[i].conectado = a->estado == WIFI_CONECTADO;
        c[i].usavel = a->estado >= WIFI_PRONTO && a->estado <= WIFI_CONECTADO;
        c[i].metrica = rede_wifi_metrica(i);
    }
    int k = wm_principal(c, WIFI_MAX_AD);
    return k >= 0 ? ads[k] : &wa_vazio;
}

/* «wlanN» (de un programa): su adaptador, o NULL. */
static wifi_ad_t *wa_por_nome(const char *nome)
{
    int k = wm_indice_nome(nome);
    if (k < 0 || k >= WIFI_MAX_AD || !ads[k] || !ads[k]->usado) return (wifi_ad_t *)0;
    return ads[k];
}

/* ------------------------------------------------------------ USB */

bool wifi_usb_reconhecer(usb_disp_t *d)
{
    if (d->id_fabricante == 0x1111 && d->id_produto == 0x1111 && d->classe == 0x08) {
        if (!aic8800_trocar_cd(d)) trocar_modo(d);   /* D499: el AIC8800 necesita su propia orden */
        return true;
    }
    int fam = wusb_familia(d->id_fabricante, d->id_produto);
    if (fam == WUSB_NINGUNO) return false;
    if (fam == WUSB_AR9271) {   /* D409: descrito, no implementado */
        klog("[WIFI] pincho %s (%04x:%04x) EXPERIMENTAL: sin probar en hardware (D409), reconocido, todavía sin driver "
             "(el firmware libre de ath9k_htc está por integrar)\n", wusb_nome_familia(fam), d->id_fabricante, d->id_produto);
        return true;
    }
    bool i0 = int_salva_desliga();
    const char *motivo = "";
    wifi_ad_t *W = wa_hueco(wm_grupo_usb(fam), &motivo);
    klog("[WIFI] pincho %s (%04x:%04x)%s, %s%s\n", wusb_nome_familia(fam), d->id_fabricante, d->id_produto,
         wusb_experimental(fam) ? " EXPERIMENTAL: sin probar en hardware (D409)" : "",
         W ? "se enciende en la tarea wifi" : motivo, W && W->idx ? (W->idx == 1 ? " (wlan1)" : W->idx == 2 ? " (wlan2)" : " (wlan3)") : "");
    if (!W) { int_restaura(i0); return true; }
    W->chip.familia = (uint8_t)fam;
    W->chip.vid = d->id_fabricante;
    W->chip.pid = d->id_produto;
    if (!d->ep_entrada || !d->ep_saida) {
        klog("[WIFI] sin endpoints bulk\n");
        W->usado = false;
        int_restaura(i0);
        return true;
    }
    d->wifi = true;
    W->via_pci = false;
    W->disp_novo = d;
    W->estado = WIFI_INICIANDO;
    int_restaura(i0);
    /* D499: el AIC8800 ya con firmware lleva también el Bluetooth (interfaz 0, HCI estándar). */
    if (fam == WUSB_AIC8800 && aic_identidade(d->id_fabricante, d->id_produto) == AIC_FMAC && d->ep_int)
        bt_usb_reconhecer_composto(d);
    wa_ligar_tarefa(W);
    acordar(&canal_tarefa);
    return true;
}

/* D280: rede_iniciar() llama aquí tras buscar la tarjeta de red: si hay una Wi-Fi PCIe conocida, la tarea
 * «wifi» de su hueco la enciende (lo lento, y lo que puede fallar, va en la tarea y no en el arranque).
 * D604: ya no espera a que no haya pincho: la tarjeta interna tiene su propio hueco. */
void wifi_pci_iniciar(void)
{
    bool i0 = int_salva_desliga();
    for (int i = 0; i < WIFI_MAX_AD; i++)
        if (ads[i] && ads[i]->usado && ads[i]->grupo == WM_GRUPO_PCI) { int_restaura(i0); return; }   /* ya está */
    int_restaura(i0);
    bool e5008 = false, iwl = false;
    if (!ar9485_procurar()) {
        /* D511: las Atheros AR5008/AR9002 (AR9285 del dv7...) tienen driver experimental; las demás, solo se registran (D410). */
        if (!ar5008_procurar()) {
            wifi_pcie_identificar();
            if (!iwl_procurar()) return;
            iwl = true;   /* D516: la tarea decide (con el ajuste) si se toca */
        } else e5008 = true;
    }
    i0 = int_salva_desliga();
    const char *motivo = "";
    wifi_ad_t *W = wa_hueco(WM_GRUPO_PCI, &motivo);
    if (!W) { int_restaura(i0); klog("[WIFI] la Wi-Fi PCIe no se usa: %s\n", motivo); return; }
    W->pci_iwl = iwl;
    W->pci_5008 = e5008;
    W->pci_novo = true;
    W->estado = WIFI_INICIANDO;
    int_restaura(i0);
    if (W->idx) klog("[WIFI] la Wi-Fi PCIe va en el hueco %d (wlan%d): hay otro adaptador (D604)\n", W->idx, W->idx);
    wa_ligar_tarefa(W);
    acordar(&canal_tarefa);
}

void wifi_usb_retirado(usb_disp_t *d)
{
    bool i0 = int_salva_desliga();
    wifi_ad_t *W = (wifi_ad_t *)0;
    for (int i = 0; i < WIFI_MAX_AD && !W; i++) {
        wifi_ad_t *a = ads[i];
        if (!a || !a->usado || a->via_pci) continue;
        if (a->disp_novo == d) { a->disp_novo = (usb_disp_t *)0; if (!a->chip.presente) a->usado = false; int_restaura(i0); return; }
        if (a->chip.d == d && a->chip.presente) W = a;
    }
    if (!W) { int_restaura(i0); return; }
    klog("[WIFI] pincho retirado%s\n", W->idx ? (W->idx == 1 ? " (wlan1)" : W->idx == 2 ? " (wlan2)" : " (wlan3)") : "");
    if (W->chip.familia == WUSB_AIC8800) aic8800_retirado();
    bool estava = W->estado == WIFI_CONECTADO;
    W->chip.presente = false;
    if (W->chip.rx_h >= 0 && d->tipo_ctl == USB_EHCI) usb_rx_fechar(d, W->chip.rx_h);
    W->chip.rx_h = -1;
    W->estado = WIFI_SEM_PINCHO;
    W->chaves_ok = false;
    W->tx_qtd = W->rx_qtd = 0;
    W->usado = false;   /* D604: el hueco queda para el siguiente (el mismo pincho al volver, si puede) */
    int_restaura(i0);
    if (estava) rede_wifi_conectada_n(W->idx, false);
    rede_wifi_registrar_n(W->idx, (placa_t *)0);
}

/* D403: el modo avión desconecta todos. */
void wifi_desconectar_todos(void)
{
    bool i0 = int_salva_desliga();
    for (int i = 0; i < WIFI_MAX_AD; i++) {
        wifi_ad_t *a = ads[i];
        if (!a || !a->usado || a->estado == WIFI_SEM_PINCHO) continue;
        a->pedido_desconectar = true;
        wpa_apagar(&a->pedido, sizeof a->pedido);
    }
    int_restaura(i0);
    acordar(&canal_tarefa);
}

bool wifi_resumo(int idx, uint32_t *estado, char *ssid, uint32_t nssid, uint8_t *qual, bool *buscando)
{
    if (idx < 0 || idx >= WIFI_MAX_AD || !ads[idx] || !ads[idx]->usado) return false;
    bool i0 = int_salva_desliga();
    wifi_ad_t *a = ads[idx];
    *estado = a->estado;
    *buscando = a->buscando || a->pedido_busca;
    *qual = (uint8_t)qualidade(a->sinal);
    ssid[0] = 0;
    if (nssid && a->estado >= WIFI_CONECTANDO && a->estado <= WIFI_CONECTADO) {
        uint32_t n = a->alvo.i.nssid < nssid - 1 ? a->alvo.i.nssid : nssid - 1;
        memcpy(ssid, a->alvo.i.ssid, n);
        ssid[n] = 0;
    }
    int_restaura(i0);
    return true;
}

void wifi_desconectar_n(int idx)
{
    if (idx < 0 || idx >= WIFI_MAX_AD || !ads[idx] || !ads[idx]->usado) return;
    bool i0 = int_salva_desliga();
    ads[idx]->pedido_desconectar = true;
    wpa_apagar(&ads[idx]->pedido, sizeof ads[idx]->pedido);
    int_restaura(i0);
    acordar(&canal_tarefa);
}

/* ------------------------------------------------------------ llamada al sistema */

static void wifi_info_de(wifi_ad_t *W, info_wifi_t *v)
{
    memset(v, 0, sizeof *v);
    v->estado = W->estado;
    txt_copia_n(v->chip, W->nome_chip, sizeof v->chip);
    txt_copia_n(v->firmware, W->chip.fw_versao, sizeof v->firmware);
    if (W->estado != WIFI_SEM_PINCHO) memcpy(v->mac, W->chip.mac, 6);
    v->buscando = W->buscando || W->pedido_busca;
    v->canal = W->chip.canal;
    if (W->estado >= WIFI_CONECTANDO && W->estado <= WIFI_CONECTADO) {
        memcpy(v->ssid, W->alvo.i.ssid, W->alvo.i.nssid);
        memcpy(v->bssid, W->alvo.bssid, 6);
        v->sinal = (signed char)W->sinal;
        v->qualidade = (unsigned char)qualidade(W->sinal);
        /* la seguridad de la conexión (no la de la red): WPA3 si se hizo SAE */
        v->seguranca = W->modo == MODO_ABERTA ? WIFI_ABERTA : W->modo == MODO_WEP ? WIFI_WEP : W->modo == MODO_SAE ? WIFI_WPA3 :
                       W->par.wpa1 ? WIFI_WPA1 : WIFI_WPA2;
        if (W->modo >= MODO_WPA) {
            if (W->par.cifra_par == WPA_CIFRA_TKIP || W->par.cifra_grupo == WPA_CIFRA_TKIP) v->detalhe |= WIFI_DET_TKIP;
            if (W->par.pmf) v->detalhe |= WIFI_DET_PMF;
            if (W->par.h2e) v->detalhe |= WIFI_DET_H2E;
        }
        /* D238: con HT, la tasa MCS (6,5 a 72,2 Mb/s); taxa_mbps sigue siendo entera (5 = 5,5). */
        bool sgi = W->chip.sgi && W->chip.taxa >= WN_TAXA_MCS0;
        v->taxa_dec = wn_taxa_dec(W->chip.taxa, sgi);
        v->taxa_mbps = (unsigned char)(v->taxa_dec / 10);
        v->mcs = W->chip.taxa >= WN_TAXA_MCS0 && W->chip.taxa <= WN_TAXA_MCS7 ? (unsigned char)(W->chip.taxa - WN_TAXA_MCS0) : 255;
        v->sgi = sgi;
        v->ht = W->chip.ht ? 1 : W->alvo.n.ht ? 2 : 0;
        uint8_t tr = W->chip.taxa_rx;
        v->taxa_rx_dec = wn_taxa_dec(tr, false);
        v->mcs_rx = tr >= WN_TAXA_MCS0 && tr <= WN_TAXA_MCS7 ? (unsigned char)(tr - WN_TAXA_MCS0) : 255;
    } else {
        v->mcs = v->mcs_rx = 255;
    }
    txt_copia_n(v->erro, W->erro, sizeof v->erro);
    v->redes = (unsigned)W->nredes;
    v->rx_quadros = W->rx_quadros;
    v->tx_quadros = W->tx_quadros;
    v->balizas = W->balizas;
    v->ind_ignoradas = W->ind_ignoradas;
    v->fullmac = via_aic() ? 1 : 0;
    v->erros_usb = W->chip.erros_usb;
    v->respostas_sondeo = W->respostas_sondeo;
    if (W->estado == WIFI_CONECTADO) v->conectado_s = (agora() - W->conectado_em) / TIQUES_POR_SEGUNDO;
    /* D238: para medir. Las transferencias en vuelo, sin tocar el USB (el
     * estado de las colas está en memoria). */
    v->rx_bytes = W->rx_bytes;
    v->tx_bytes = W->tx_bytes;
    v->rx_usb = W->chip.rx_transf;
    v->tx_usb = W->chip.tx_transf;
    v->rx_agregadas_max = W->chip.rx.max_por_transf;
    v->tx_cola_llena = W->chip.tx_cheia;
    v->tx_perdidas = W->chip.tx_perdidas;
    v->rx_huecos = W->rx_huecos;
    v->rx_reintentos = W->rx_reintentos;
    v->rx_dados_par = W->rx_dados_par;
    v->rx_msdu = W->rx_msdu;
    v->rx_fila_llena = W->rx_fila_cheia;
    if (via_iwl()) iwl_contadores_rx(&v->rx_chip_invalidas, &v->rx_chip_cola_llena, &v->rx_chip_sin_oyente);
    v->addba_rechazados = W->addba_recusados;
    v->rx_cola = W->chip.rx_fila;
    v->tx_cola = W->chip.tx_fila;
    if (W->estado != WIFI_SEM_PINCHO && W->chip.presente) {
        uint32_t vrx = 0, vtx = 0;
        if (!W->via_pci && !via_rt() && !via_aic()) r88e_em_voo(&W->chip, &vrx, &vtx);   /* sin drv_em_voo: no es la tarea */
        v->rx_en_vuelo = (unsigned char)vrx;
        v->tx_en_vuelo = (unsigned char)vtx;
    }
}

/* El principal (D604): la bandeja e infopc. */
void wifi_info(info_wifi_t *v)
{
    bool i0 = int_salva_desliga();
    wifi_info_de(wa_principal(), v);
    int_restaura(i0);
}

/* D604: lo que lista «wifi adaptadores». */
static void adaptador_preencher(wifi_ad_t *a, adaptador_wifi_t *o, bool principal)
{
    memset(o, 0, sizeof *o);
    snformatar(o->nome, sizeof o->nome, "wlan%d", a->idx);
    o->indice = (unsigned char)a->idx;
    o->estado = a->estado;
    o->principal = principal;
    txt_copia_n(o->chip, a->nome_chip[0] ? a->nome_chip : a->via_pci ? "Wi-Fi PCIe" : "pincho USB", sizeof o->chip);
    if (a->estado != WIFI_SEM_PINCHO) memcpy(o->mac, a->chip.mac, 6);
    if (a->estado >= WIFI_CONECTANDO && a->estado <= WIFI_CONECTADO) {
        memcpy(o->ssid, a->alvo.i.ssid, a->alvo.i.nssid);
        o->sinal = (signed char)a->sinal;
        o->qualidade = (unsigned char)qualidade(a->sinal);
    }
    o->metrica = rede_wifi_metrica(a->idx);
    o->usb = !a->via_pci;
    o->buscando = a->buscando || a->pedido_busca;
    txt_copia_n(o->erro, a->erro, sizeof o->erro);
}

int32_t sis_wifi(uint32_t op, uint32_t ptr, uint32_t n, uint32_t d_, uint32_t e_)
{
    (void)e_;
    /* D403: con el modo avión (la tecla de la radio) no se busca ni se conecta. */
    if (acoes_radio_apagada() && (op == WIFI_BUSCAR || op == WIFI_CONECTAR)) return ERRO_OCUPADO;
    if (op == WIFI_ADAPTADORES) {
        if (n > WIFI_MAX_AD) n = WIFI_MAX_AD;
        if (!usuario_ok((void *)ptr, n * sizeof(adaptador_wifi_t), true)) return ERRO_ENDERECO;
        wifi_ad_t *p = wa_principal();
        uint32_t k = 0;
        for (int i = 0; i < WIFI_MAX_AD && k < n; i++)
            if (ads[i] && ads[i]->usado && ads[i]->estado != WIFI_SEM_PINCHO)
                adaptador_preencher(ads[i], (adaptador_wifi_t *)ptr + k++, ads[i] == p);
        return (int32_t)k;
    }
    /* D604: el 4.º argumento es el nombre de la interfaz («wlan1»); 0 = el principal (lo de antes). */
    wifi_ad_t *W;
    if (d_) {
        char nome[16];
        int r = usuario_texto((const char *)d_, nome, sizeof nome);
        if (r < 0) return r;
        W = wa_por_nome(nome);
        if (!W) return ERRO_NAO_EXISTE;
    } else W = wa_principal();
    switch (op) {
    case WIFI_ESTADO: {
        uint32_t tam = (n && n < sizeof(info_wifi_t)) ? n : sizeof(info_wifi_t);
        if (!usuario_ok((void *)ptr, tam, true)) return ERRO_ENDERECO;
        static info_wifi_t v;
        wifi_info_de(W, &v);
        memcpy((void *)ptr, &v, tam);
        return W->estado == WIFI_SEM_PINCHO ? ERRO_NAO_EXISTE : 0;
    }
    case WIFI_BUSCAR:
        if (W->estado == WIFI_SEM_PINCHO || W->estado == WIFI_INICIANDO) return ERRO_NAO_EXISTE;
        if (W->estado == WIFI_FALHOU || W->estado == WIFI_SEM_FIRMWARE) return ERRO_OCUPADO;
        W->pedido_busca = true;
        acordar(&canal_tarefa);
        return 0;
    case WIFI_REDES: {
        if (n > MAX_REDES) n = MAX_REDES;
        if (!usuario_ok((void *)ptr, n * sizeof(rede_wifi_t), true)) return ERRO_ENDERECO;
        rede_wifi_t *o = (rede_wifi_t *)ptr;
        uint32_t k = 0;
        for (int i = 0; i < W->nredes && k < n; i++, k++) {
            memset(&o[k], 0, sizeof o[k]);
            memcpy(o[k].ssid, W->redes[i].i.ssid, W->redes[i].i.nssid);
            memcpy(o[k].bssid, W->redes[i].bssid, 6);
            o[k].canal = W->redes[i].i.canal;
            o[k].sinal = W->redes[i].rssi;
            o[k].seguranca = W->redes[i].i.seguranca;
            o[k].suportada = suportada(&W->redes[i]);
            o[k].qualidade = (unsigned char)qualidade(W->redes[i].rssi);
            o[k].oculta = W->redes[i].i.nssid == 0;
            const wpa_bss_t *b = &W->redes[i].i;
            bool tkip = b->nrsn ? (b->cifra_grupo == WPA_CIFRA_TKIP || b->cifras_par == (1u << WPA_CIFRA_TKIP)) :
                        (b->wpa1 && (b->wpa1_grupo == WPA_CIFRA_TKIP || b->wpa1_pares == (1u << WPA_CIFRA_TKIP)));
            o[k].detalhe = (unsigned char)((tkip ? WIFI_DET_TKIP : 0) | (b->mfpr ? WIFI_DET_PMF : 0) |
                                           (b->h2e ? WIFI_DET_H2E : 0) | (b->so_h2e ? WIFI_DET_SO_H2E : 0));
        }
        return (int32_t)k;
    }
    case WIFI_CONECTAR: {
        if (!usuario_ok((void *)ptr, sizeof(pedido_wifi_t), false)) return ERRO_ENDERECO;
        if (W->estado == WIFI_SEM_PINCHO || W->estado == WIFI_INICIANDO) return ERRO_NAO_EXISTE;
        if (W->estado == WIFI_FALHOU || W->estado == WIFI_SEM_FIRMWARE) return ERRO_OCUPADO;
        pedido_wifi_t p = *(const pedido_wifi_t *)ptr;
        p.ssid[32] = 0;
        if (!p.ssid[0]) return ERRO_INVALIDO;
        W->pedido = p;
        wpa_apagar(&p, sizeof p);
        W->erro[0] = 0;
        W->auto_conectar = true;
        W->pedido_conectar = true;
        acordar(&canal_tarefa);
        return 0;
    }
    case WIFI_DESCONECTAR:
        if (W->estado == WIFI_SEM_PINCHO) return ERRO_NAO_EXISTE;
        W->pedido_desconectar = true;
        bool i0 = int_salva_desliga();
        wpa_apagar(&W->pedido, sizeof W->pedido);
        int_restaura(i0);
        acordar(&canal_tarefa);
        return 0;
    }
    return ERRO_INVALIDO;
}
