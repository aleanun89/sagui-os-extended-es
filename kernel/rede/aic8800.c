// SPDX-License-Identifier: GPL-2.0-or-later
/* aic8800.c - el pincho Wi-Fi 6 + Bluetooth Aicsemi AIC8800D80 («88M80»), D499.
 * EXPERIMENTAL: la carga del firmware se probó en el pincho real (desde Linux, con el mismo
 * código: tools/aic8800_usbfs.c); lo FullMAC (búsqueda, conexión, datos) y el Bluetooth,
 * todavía no.
 *
 * Lo llama wifi.c desde la tarea «wifi» (todo puede dormir). Tres identidades USB:
 *   1111:1111  CD virtual: aic8800_trocar_cd manda la orden SCSI FD..F2 (en usb.c, al enumerar);
 *   a69c:8d80  ROM: aic8800_iniciar sube el firmware de /lib/firmware/aic8800D80/ y lo
 *              arranca; el pincho se desconecta y vuelve como...
 *   a69c:8d81  FullMAC: aic8800_iniciar arranca el firmware (MAC, versión, interfaz de
 *              estación). Las tramas van como Ethernet con un descriptor delante; las de
 *              entrada son 802.11 ya descifradas; la MLME es del firmware.
 * El formato de todo está en aic8800_logica.h (pura, probada en el anfitrión).
 *
 * USB del 8d81: la interfaz principal es la del Wi-Fi (usb.c la elige por
 * usb_interface_vendor_primeiro); si tiene un segundo par de endpoints bulk, son los de
 * mensajes (CONFIG_USB_MSG_OUT_EP / MSG_IN_EP del driver de Linux). La entrada de datos va por
 * la recepción continua de siempre (usb_rx_*); la de mensajes, por una lectura armada con el
 * xHCI y, con el EHCI (una sola recepción continua por controlador), por lecturas cortas. */
#include "wifi.h"
#include "console.h"
#include "memoria.h"
#include "processo.h"
#include "relogio.h"
#include "texto.h"
#include "cpu.h"
#include "vfs.h"
#include "xhci.h"
#include "rede.h"

#define AIC_LOG(...) klog(__VA_ARGS__)
#include "aic8800_logica.h"

#define DIR_FW   "/lib/firmware/aic8800D80/"
#define RX_TAM   16384

static aic_t aic;                 /* transporte, búferes y lo que se va sabiendo */
static aic_fmac_t fm;
static r88e_t *rr;                /* el chip de wifi.c (para el transporte) */
static int reinicios;            /* D515: reinicios a la ROM de este arranque (como mucho 2) */
static bool fmac;                 /* el 8d81 ya arrancado */
static uint8_t ep_msg_out, ep_msg_in;   /* con 0x80; 0 = no hay */
static int rx_msg_h = -1;
static bool msg_por_sondeo;       /* EHCI: el de mensajes se lee con plazo corto */
static uint32_t buf_dados, buf_msg;     /* físicos, 16 KB alineados a 16 KB */
static uint8_t sta_ap = 0xFF;     /* índice de la estación del punto de acceso (SM_CONNECT_IND) */
static uint8_t rxb[RX_TAM];
static aic8800_eth_t cb_eth;
static aic8800_ind_t cb_ind;
static uint32_t pacotes_dados, pacotes_msg, descartados;

/* ------------------------------------------------------------ transporte */

static void esperar_ms(void *c, uint32_t ms)
{
    (void)c;
    uint32_t tiques = (ms * TIQUES_POR_SEGUNDO + 999) / 1000;
    if (!tiques) tiques = 1;
    static const char canal = 0;
    processo_atual()->acordar_em = relogio_tiques() + tiques;
    bool i0 = int_salva_desliga();
    bloquear(&canal);
    ceder();
    int_restaura(i0);
}

static int es_enviar(void *c, const uint8_t *b, uint32_t n)
{
    (void)c;
    if (!rr || !rr->presente) return -1;
    int r = ep_msg_out ? usb_bulk_ep(rr->d, ep_msg_out, (void *)b, n, 2000) : usb_bulk(rr->d, false, (void *)b, n);
    if (r < 0) rr->erros_usb++;
    return r < 0 ? -1 : 0;
}

/* Lo que haya en los endpoints de entrada, sin esperar (FullMAC): >0 bytes, 0 nada, <0 error. */
static int ler_agora(uint8_t *b, uint32_t max)
{
    if (ep_msg_in) {
        int r;
        if (msg_por_sondeo) r = usb_bulk_ep(rr->d, ep_msg_in, b, max, 3);
        else r = usb_rx_ler_ep(rr->d, rx_msg_h, ep_msg_in, b, (int)max);
        if (r == USB_ERRO_TEMPO) r = 0;
        if (r > 0) { pacotes_msg++; return r; }
        if (r < 0 && r != USB_ERRO_TEMPO) rr->erros_usb++;
    }
    if (rr->rx_h >= 0) {
        int r = usb_rx_ler(rr->d, rr->rx_h, b, (int)max);
        if (r > 0) { pacotes_dados++; rr->rx_transf++; rr->rx_bytes_usb += (uint32_t)r; }
        return r;
    }
    return 0;
}

static int es_receber(void *c, uint8_t *b, uint32_t max, uint32_t ms)
{
    (void)c;
    if (!rr || !rr->presente) return -1;
    if (!fmac) {   /* la ROM: una lectura con plazo (no hay nada más en el pincho) */
        int r = usb_bulk_ep(rr->d, (uint8_t)(0x80 | rr->d->ep_entrada), b, max, ms ? ms : 1);
        if (r == USB_ERRO_TEMPO) return 0;
        if (r < 0) rr->erros_usb++;
        return r;
    }
    uint32_t fim = relogio_tiques() + (ms * TIQUES_POR_SEGUNDO + 999) / 1000;
    for (;;) {
        int r = ler_agora(b, max);
        if (r != 0) return r;
        if ((int32_t)(relogio_tiques() - fim) >= 0) return 0;
        esperar_ms(0, 10);
    }
}

static int es_ler(void *c, const char *nome, uint8_t **d, uint32_t *n)
{
    (void)c;
    char ruta[96];
    snformatar(ruta, sizeof ruta, DIR_FW "%s", nome);
    if (vfs_ler_inteiro(ruta, d, n) < 0) { klog("[WIFI] AIC8800: falta %s\n", ruta); return -1; }
    return 0;
}

static void es_soltar(void *c, uint8_t *d) { (void)c; kfree(d); }

/* ------------------------------------------------------------ USB */

bool usb_interface_vendor_primeiro(uint16_t vid, uint16_t pid) { return aic_identidade(vid, pid) == AIC_FMAC; }

/* Una orden SCSI por Bulk-Only: CBW, datos (si los hay) y CSW. Estado del CSW o -1. */
static int bot(usb_disp_t *d, const uint8_t *cdb, uint8_t ncdb, uint8_t *dados, uint32_t n, uint32_t tag)
{
    uint8_t cbw[31], csw[13];
    memset(cbw, 0, sizeof cbw);
    cbw[0] = 'U'; cbw[1] = 'S'; cbw[2] = 'B'; cbw[3] = 'C';
    cbw[4] = (uint8_t)tag; cbw[5] = (uint8_t)(tag >> 8);
    cbw[8] = (uint8_t)n; cbw[9] = (uint8_t)(n >> 8);
    cbw[12] = n ? 0x80 : 0;
    cbw[14] = ncdb;
    memcpy(cbw + 15, cdb, ncdb);
    if (usb_bulk(d, false, cbw, sizeof cbw) < 0) return -1;
    if (n && usb_bulk(d, true, dados, n) < 0) return -1;
    if (usb_bulk(d, true, csw, sizeof csw) < 13) return -1;
    return csw[12];
}

/* 1111:1111 (CD virtual): si es el AIC8800 (por las cadenas o por el INQUIRY), manda la orden
 * de cambio de modo y devuelve true; si no (los Realtek con el mismo VID:PID), false y no toca
 * nada más que el INQUIRY. Se llama desde usb.c al enumerar. */
bool aic8800_trocar_cd(usb_disp_t *d)
{
    if (!d->ep_entrada || !d->ep_saida) return false;
    bool e = aic_cd_por_cadenas(d->fabricante, d->produto);
    uint8_t inq[36];
    memset(inq, 0, sizeof inq);
    if (!e) {
        static const uint8_t cdb[6] = { 0x12, 0, 0, 0, 36, 0 };
        if (bot(d, cdb, 6, inq, 36, 0x41494331) >= 0) e = aic_cd_por_inquiry(inq, 36);
    }
    if (!e) return false;
    klog("[WIFI] %04x:%04x «%s» «%s» es el CD virtual del Aicsemi AIC8800 (D499, EXPERIMENTAL): orden de cambio de modo FD..F2\n",
         d->id_fabricante, d->id_produto, d->fabricante, d->produto);
    uint8_t cbw[31], csw[13];
    aic_cbw_troca(cbw, 0x41494332);
    if (usb_bulk(d, false, cbw, sizeof cbw) < 0) { klog("[WIFI] AIC8800: la orden no salió\n"); return true; }
    int r = usb_bulk(d, true, csw, sizeof csw);
    klog("[WIFI] AIC8800: CSW %d bytes, estado %d; debe volver como a69c:8d80\n", r, r == 13 ? csw[12] : -1);
    return true;
}

/* ------------------------------------------------------------ arranque */

static void preparar_transporte(r88e_t *r)
{
    rr = r;
    aic.es.ctx = 0;
    aic.es.enviar = es_enviar;
    aic.es.receber = es_receber;
    aic.es.ler = es_ler;
    aic.es.soltar = es_soltar;
    aic.es.esperar = esperar_ms;
    aic.erros = aic.sem_resposta = 0;
    aic.escritas = aic.blocos = aic.bytes = 0;
}

static bool reservar_buffers(void)
{
    if (buf_dados) return true;
    uint32_t b = memfisica_alocar_seguidas(12);   /* 48 KB: caben dos de 16 KB alineados a 16 KB */
    if (!b) return false;
    buf_dados = (b + 0x3FFFu) & ~0x3FFFu;
    buf_msg = buf_dados + RX_TAM;
    return true;
}

/* Devuelve 1 si cargó el firmware (el pincho se va y vuelve como 8d81), 0 si el FullMAC quedó
 * listo y -1 si falló (con *motivo). */
int aic8800_iniciar(r88e_t *r, const char **motivo)
{
    usb_disp_t *d = r->d;
    preparar_transporte(r);
    fmac = false;
    ep_msg_out = ep_msg_in = 0;
    rx_msg_h = -1;
    msg_por_sondeo = false;
    sta_ap = 0xFF;
    r->rx_h = -1;
    int id = aic_identidade(r->vid, r->pid);
    if (d->velocidade != USB_VEL_ALTA && d->velocidade != USB_VEL_SUPER && d->velocidade != USB_VEL_SUPERP) {
        /* El driver de Linux tampoco sigue: el firmware pide alta velocidad. */
        *motivo = "el AIC8800 necesita un puerto USB 2.0 de alta velocidad (480 Mb/s) o 3.0";
        return -1;
    }
    if (id == AIC_ROM) {
#ifdef SAGUI_SEM_FIRMWARE
        *motivo = "esta compilación no lleva firmware (SEM_FIRMWARE=1)";
        return -1;
#else
        klog("[WIFI] AIC8800: ROM de arranque (%04x:%04x): se carga el firmware de " DIR_FW "\n", r->vid, r->pid);
        uint32_t t0 = relogio_tiques();
        /* D515: la tarea wifi arranca antes de que se monte la raíz (el firmware vive en SAGUI-RAIZ, no en el
         * ramdisk): si falta la tabla de parches, se espera hasta 60 s a que aparezca, sin dar el pincho por perdido. */
        for (int e = 0; e < 30; e++) {
            uint8_t *t; uint32_t nt;
            if (vfs_ler_inteiro(DIR_FW "fw_patch_table_8800d80_u02.bin", &t, &nt) == 0) { kfree(t); break; }
            if (e == 0) klog("[WIFI] AIC8800: el firmware aún no está en %s (¿la raíz sin montar?): se espera hasta 60 s\n", DIR_FW);
            esperar_ms(0, 2000);
            if (!r->presente) { *motivo = "el pincho se retiró mientras se esperaba el firmware"; return -1; }
        }
        int rc = aic_carregar(&aic);
        if (rc < 0) {   /* D515: una carga a medias (8d80 con parte del firmware): se repite entera una vez */
            klog("[WIFI] AIC8800: la carga falló en «%s» (%s); se repite una vez\n", aic.passo, aic.motivo);
            rc = aic_carregar(&aic);
        }
        if (rc < 0) {
            static char m[96];
            snformatar(m, sizeof m, "la carga del firmware falló en «%s»: %s", aic.passo, aic.motivo);
            *motivo = m;
            klog("[WIFI] AIC8800: %s (%u errores USB, %u sin respuesta)\n", m, aic.erros, aic.sem_resposta);
            if (aic.motivo && !txt_compara(aic.motivo, "falta el fichero de firmware"))
                klog("[WIFI] AIC8800: el firmware de Aicsemi no va en las imágenes públicas (licencia sin aclarar, D499); "
                     "en las privadas lo baja tools/aic8800_firmware.sh\n");
            return -1;
        }
        klog("[WIFI] AIC8800: firmware cargado en %u ms; parche del Bluetooth «%s»; el pincho vuelve como a69c:8d81\n",
             (relogio_tiques() - t0) * (1000u / TIQUES_POR_SEGUNDO), aic.bt_versao);
        return 1;
#endif
    }
    if (id != AIC_FMAC) { *motivo = "identidad USB del AIC8800 desconocida"; return -1; }
    /* Los endpoints: el par principal es el de datos; un segundo par en la misma interfaz, el de mensajes. */
    for (int i = 0; i < d->n_extra && i < USB_MAX_EXTRA; i++) {
        if (d->extra[i].interface != d->interface) continue;
        if ((d->extra[i].ep & 0x80) && !ep_msg_in) ep_msg_in = d->extra[i].ep;
        if (!(d->extra[i].ep & 0x80) && !ep_msg_out) ep_msg_out = d->extra[i].ep;
    }
    klog("[WIFI] AIC8800 FullMAC (%04x:%04x), interfaz %u: datos %x/%x, mensajes %x/%x, %d endpoints de más\n", r->vid, r->pid,
         d->interface, d->ep_saida, 0x80 | d->ep_entrada, ep_msg_out, ep_msg_in, d->n_extra);
    if (!reservar_buffers()) { *motivo = "sin memoria para los búferes de recepción"; return -1; }
    r->rx_h = usb_rx_abrir(d, buf_dados, RX_TAM);
    if (r->rx_h < 0) { *motivo = "no se pudo abrir la recepción continua del USB"; return -1; }
    if (ep_msg_in) {
        rx_msg_h = usb_rx_abrir_ep(d, ep_msg_in, buf_msg, RX_TAM);
        msg_por_sondeo = rx_msg_h < 0;
        if (msg_por_sondeo) klog("[WIFI] AIC8800: el endpoint de mensajes se lee con plazo corto (%s)\n", usb_nome_ctl(d->tipo_ctl));
    }
    fmac = true;
    if (aic_fmac_iniciar(&aic, &fm) < 0) {
        static char m[96];
        snformatar(m, sizeof m, "el firmware FullMAC no arrancó en «%s»: %s", aic.passo, aic.motivo);
        *motivo = m;
        klog("[WIFI] AIC8800: %s (%u errores USB, %u sin respuesta, %u paquetes)\n", m, aic.erros, aic.sem_resposta,
             pacotes_dados + pacotes_msg);
        /* Como aic_load_fw con un 8d81 que no cargó él (un reinicio en caliente desde otro sistema): se manda
         * a la ROM (DBG_START_APP de tipo REBOOT) y se vuelve a cargar. Como mucho dos veces por arranque. */
        if (reinicios < 2) {
            reinicios++;
            if (aic_reiniciar(&aic) == 0) {
                klog("[WIFI] AIC8800: se manda a la ROM para cargar el firmware otra vez (%d de 2)\n", reinicios);
                return 1;
            }
        }
        return -1;
    }
    reinicios = 0;
    memcpy(r->mac, fm.mac, 6);
    txt_copia_n(r->fw_versao, fm.fw[0] ? fm.fw : "?", sizeof r->fw_versao);
    klog("[WIFI] AIC8800: firmware «%s», LMAC %08x, MAC %02x:%02x:%02x:%02x:%02x:%02x (eFuse), interfaz %u%s\n", fm.fw,
         fm.versao_lmac, fm.mac[0], fm.mac[1], fm.mac[2], fm.mac[3], fm.mac[4], fm.mac[5], fm.vif, fm.tem_5g ? ", 5 GHz (no se usa)" : "");
    return 0;
}

/* ------------------------------------------------------------ recepción */

/* Lo que llega mientras se espera una confirmación (dentro de pedir) se guarda y se atiende al
 * salir: los avisos pueden pedir otra orden (el saludo instala claves) y aic_pedido_ind no es
 * reentrante (un solo búfer de recepción). */
#define ADIADAS 8
static uint8_t adiada[ADIADAS][2048 + 64];
static uint16_t nadiada[ADIADAS];
static int n_adiadas, profundidade;

static void atender(const aic_pacote_t *p);

static void despachar(void *ctx, const aic_pacote_t *p)
{
    (void)ctx;
    if (profundidade > 0) {
        if (n_adiadas < ADIADAS && p->n <= sizeof adiada[0]) {
            memcpy(adiada[n_adiadas], p->q, p->n);
            nadiada[n_adiadas++] = (uint16_t)p->n;
        } else descartados++;
        return;
    }
    atender(p);
}

static void atender_adiadas(void)
{
    while (n_adiadas > 0 && profundidade == 0) {
        static uint8_t b[2048 + 64];
        uint32_t n = nadiada[0];
        memcpy(b, adiada[0], n);
        for (int i = 1; i < n_adiadas; i++) { memcpy(adiada[i - 1], adiada[i], nadiada[i]); nadiada[i - 1] = nadiada[i]; }
        n_adiadas--;
        uint32_t pos = 0;
        aic_pacote_t p;
        if (aic_rx_proximo(b, n, &pos, &p) == 1) atender(&p);
    }
}

static void atender(const aic_pacote_t *p)
{
    if (p->tipo == AIC_USB_DADOS) {
        static uint8_t eth[ETH_MAX + 64];
        int rssi = 0;
        bool eapol = false;
        uint32_t n = aic_rx_eth(p, eth, sizeof eth, &rssi, &eapol);
        if (n && cb_eth) cb_eth(eth, n, rssi, eapol);
        else descartados++;
        return;
    }
    if (p->tipo != AIC_USB_CFG_RESP) return;
    if (p->id == AIC_SM_CONNECT_IND && p->npar >= 11 && aic_l16(p->par) == 0) sta_ap = p->par[10];
    if (cb_ind) cb_ind(p->id, p->par, p->npar);
}

/* Lo que haya llegado: cada trama de datos a «eth» (Ethernet) y cada mensaje a «ind». */
int aic8800_receber(r88e_t *r, aic8800_eth_t eth, aic8800_ind_t ind)
{
    if (!fmac || !r->presente) return 0;
    cb_eth = eth;
    cb_ind = ind;
    int n = ler_agora(rxb, sizeof rxb);
    if (n <= 0) return n;
    uint32_t pos = 0;
    aic_pacote_t p;
    int k;
    while ((k = aic_rx_proximo(rxb, (uint32_t)n, &pos, &p)) == 1) despachar(0, &p);
    if (k < 0) descartados++;
    atender_adiadas();
    return n;
}

/* ------------------------------------------------------------ órdenes */

static int pedir(uint16_t id, uint16_t dest, const void *par, uint16_t n, uint16_t cfm, void *out, uint32_t max, uint32_t ms)
{
    if (!fmac) return -1;
    profundidade++;
    int r = aic_pedido_ind(&aic, id, dest, par, n, cfm, out, max, despachar, 0, ms);
    profundidade--;
    if (profundidade == 0) atender_adiadas();
    return r;
}

int aic8800_buscar(r88e_t *r, const uint8_t *ssid, uint8_t nssid)
{
    (void)r;
    static uint8_t par[AIC_SZ_SCANU_START];
    aic_montar_busca(par, fm.vif, ssid, nssid);
    /* La confirmación inmediata es SCANU_START_CFM_ADDTIONAL; el fin, SCANU_START_CFM (lo ve wifi.c). */
    return pedir(AIC_SCANU_START_REQ, AIC_TASK_SCANU, par, AIC_SZ_SCANU_START, AIC_SCANU_START_CFM_ADD, (void *)0, 0, 2000) < 0 ? -1 : 0;
}

int aic8800_conectar(r88e_t *r, const uint8_t *ssid, uint8_t nssid, const uint8_t bssid[6], uint8_t canal, bool wpa,
                     const uint8_t *ies, uint16_t nies)
{
    (void)r;
    static uint8_t par[AIC_SZ_SM_CONNECT];
    uint8_t cfm[4] = { 0xFF };
    sta_ap = 0xFF;
    uint16_t freq = canal == 14 ? 2484 : (uint16_t)(2407 + 5 * canal);
    aic_montar_conexao(par, fm.vif, ssid, nssid, bssid, freq, wpa, ies, nies);
    if (pedir(AIC_SM_CONNECT_REQ, AIC_TASK_SM, par, AIC_SZ_SM_CONNECT, AIC_SM_CONNECT_CFM, cfm, 1, 2000) < 0) return -1;
    if (cfm[0] != 0) klog("[WIFI] AIC8800: SM_CONNECT_CFM con estado %u\n", cfm[0]);
    return cfm[0] == 0 ? 0 : -1;
}

void aic8800_desconectar(r88e_t *r)
{
    (void)r;
    uint8_t par[AIC_SZ_SM_DISCONNECT];
    memset(par, 0, sizeof par);
    aic_p16(par, 3);     /* WLAN_REASON_DEAUTH_LEAVING */
    par[2] = fm.vif;
    pedir(AIC_SM_DISCONNECT_REQ, AIC_TASK_SM, par, sizeof par, AIC_SM_DISCONNECT_CFM, (void *)0, 0, 2000);
    sta_ap = 0xFF;
}

/* La clave de par (de_par) o la de grupo «idx», con el cifrado de wpa.h (CCMP o TKIP). */
int aic8800_chave(r88e_t *r, bool de_par, uint8_t idx, const uint8_t *k, uint8_t nk, bool tkip)
{
    (void)r;
    static uint8_t par[AIC_SZ_MM_KEY_ADD];
    uint8_t cfm[2] = { 0xFF, 0 };
    if (de_par && sta_ap == 0xFF) { klog("[WIFI] AIC8800: clave de par sin índice del punto de acceso\n"); return -1; }
    aic_montar_chave(par, fm.vif, sta_ap, de_par ? 0 : idx, k, nk, tkip ? AIC_CIFRA_TKIP : AIC_CIFRA_CCMP, de_par);
    if (pedir(AIC_MM_KEY_ADD_REQ, AIC_TASK_MM, par, AIC_SZ_MM_KEY_ADD, AIC_MM_KEY_ADD_CFM, cfm, 2, 2000) < 0) return -1;
    if (cfm[0] != 0) { klog("[WIFI] AIC8800: MM_KEY_ADD_CFM con estado %u\n", cfm[0]); return -1; }
    return 0;
}

/* Abre (o cierra) el puerto controlado: hasta abrirlo solo pasa el EAPOL. */
int aic8800_porta(r88e_t *r, bool aberta)
{
    (void)r;
    uint8_t par[2] = { sta_ap, (uint8_t)(aberta ? 1 : 0) };
    if (sta_ap == 0xFF) return -1;
    return pedir(AIC_ME_SET_CONTROL_PORT_REQ, AIC_TASK_ME, par, 2, AIC_ME_SET_CONTROL_PORT_CFM, (void *)0, 0, 2000) < 0 ? -1 : 0;
}

int aic8800_enviar_eth(r88e_t *r, const uint8_t *eth, uint32_t n)
{
    static uint8_t b[ETH_MAX + 64];
    if (!fmac || !r->presente || sta_ap == 0xFF) return -1;
    uint32_t k = aic_montar_dados(b, sizeof b, eth, n, fm.vif, sta_ap, 0);
    if (!k) return -1;
    int x = usb_bulk(r->d, false, b, k);
    if (x < 0) { r->erros_usb++; r->tx_falhas++; return -1; }
    r->tx_transf++;
    r->tx_bytes_usb += k;
    return 0;
}

uint8_t aic8800_sta_ap(void) { return sta_ap; }

/* Para «wifi» y el registro: el estado del transporte. */
void aic8800_contadores(uint32_t *dados, uint32_t *msg, uint32_t *desc)
{
    *dados = pacotes_dados;
    *msg = pacotes_msg;
    *desc = descartados;
}

void aic8800_retirado(void)
{
    fmac = false;
    rr = (r88e_t *)0;
    rx_msg_h = -1;
    sta_ap = 0xFF;
}
