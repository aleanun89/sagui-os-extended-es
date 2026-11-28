// SPDX-License-Identifier: GPL-2.0-or-later
/* usbbt.c - transporte USB de la pila Bluetooth y llamada SIS_BLUETOOTH (D279, mejora 059).
 *
 * Transporte HCI sobre USB (Bluetooth Core, volumen 4 parte B), clase 0xE0/0x01/0x01 (controlador
 * Bluetooth inalámbrico, programación Bluetooth), sin firmware (CSR8510 y cualquier controlador que
 * arranque listo):
 *   - órdenes HCI: petición de clase al endpoint 0 (bmRequestType 0x20, bRequest 0, wIndex = interfaz);
 *   - eventos HCI: endpoint de interrupción de entrada de la interfaz 0 (un evento puede llegar en
 *     varios paquetes de mps bytes: se reensambla por su longitud);
 *   - datos ACL: endpoint bulk de entrada (recepción continua, como el Wi-Fi) y de salida.
 * Una tarea del kernel, «bluetooth», hace de bomba (cada tic, 10 ms) y es la única que toca la pila
 * de kernel/bluetooth/: las llamadas al sistema solo dejan peticiones en una cola. Los informes de los
 * teclados y ratones Bluetooth entran por hid.c, el mismo camino que los USB.
 * Por UHCI (D389) la recepción ACL es un flujo de paquetes de 64 bytes (uhci_rx_*) y aquí se
 * reconstruyen los paquetes ACL por la longitud de su cabecera, como los eventos.
 * Sin recepción ACL (OHCI: no tiene recepción bulk continua) solo funcionan las órdenes y los
 * eventos: se puede buscar pero no emparejar ni conectar.
 * Las claves de enlace se guardan en /etc/bluetooth.conf y, si está montada, en SAGUI-CONF (D255). */
#include "usb.h"
#include "abi.h"
#include "bluetooth.h"
#include "conf_sistema.h"
#include "console.h"
#include "cpu.h"
#include "memoria.h"
#include "montagem.h"
#include "processo.h"
#include "relogio.h"
#include "sistema.h"
#include "texto.h"
#include "trava.h"
#include "vfs.h"
#include "xhci.h"
#include "../bluetooth/bt.h"
#include "../bluetooth/bt_fw.h"
#include "../bluetooth/bt_intel.h"   /* D516: Intel AX201/AX210 */
#include "../bluetooth/bt_adapt.h"   /* D516: varios controladores a la vez */
#include "portas.h"

#define CONF_RAM   "/etc/bluetooth.conf"
#define CONF_DISCO CONF_PONTO "/etc/bluetooth.conf"
#define RX_TAM     16384u
#define FILA_MAX   8

_Static_assert(BT_PRONTO == BTA_PRONTO && BT_APAGADO == BTA_APAGADO && BT_FALHOU == BTA_FALHOU, "ABI de estados Bluetooth");
_Static_assert(BT_D_CONECTADO == BTD_CONECTADO && BT_D_ERRO == BTD_ERRO && BT_T_COMBO == BTT_COMBO, "ABI de dispositivos Bluetooth");
_Static_assert(BT_T_BLE == BTT_BLE && BT_T_BLE_HID == BTT_BLE_HID, "ABI de dispositivos BLE");

static usb_disp_t *dev;            /* el controlador atendido */
static usb_disp_t *dev_novo;       /* el que la tarea tiene que abrir (el activo de «ads») */
static bt_ads_t ads = { .ativo = -1 };   /* D516: todos los controladores enchufados; uno solo tiene la pila.
                                         * ¡ativo = -1! A cero (sin iniciar) el primero se creía ya activo y nunca se abría. */
static int usar_pend = -1;         /* D516: «bluetooth usar N» pendiente */
static bool sem_hci;               /* D516: el firmware del activo falló: no se inicia el HCI */
static bool retirado;              /* se retiró: la tarea limpia */
static bool tarea_creada, gestor_listo;
static bool ath_pend;              /* Atheros: firmware cargado, esperando la reenumeración */
static uint32_t ath_hasta;
static int  int_h = -1, rx_h = -1;
static uint32_t rx_buf;            /* buffer físico de recepción ACL (16 KB alineado a 16 KB) */
static bool sin_acl;
/* D499: en un compuesto con la interfaz del Wi-Fi como principal (el AIC8800), los endpoints ACL
 * son de los «extra» (los de la interfaz 0); 0 = los principales, como siempre. */
static uint8_t acl_in, acl_out;
static const char canal = 0;

static uint8_t ev_buf[272];
static int ev_n, ev_esperado;
static uint32_t ev_t;
static uint32_t errores_int, errores_acl;
static uint8_t tx[1100] ALINHADO(4);
static uint8_t rx[1100] ALINHADO(4);
static uint8_t acl_buf[4 + 1024];  /* UHCI: paquete ACL a medio reconstruir */
static int acl_n;
static uint32_t acl_t, acl_descartados;

typedef struct { int op, arg; } pedido_t;
static pedido_t fila[FILA_MAX];
static int f_cab, f_cnt;

/* ------------------------------------------------------------ plataforma de la pila */

static int p_cmd(const uint8_t *p, int n)
{
    if (!dev || n > (int)sizeof tx) return -1;
    memcpy(tx, p, (size_t)n);
    return usb_controle(dev, 0x20, 0, 0, 0, tx, (uint16_t)n) < 0 ? -1 : 0;
}

static int acl_enviar(int n)
{
    if (acl_out) return usb_bulk_ep(dev, acl_out, tx, (uint32_t)n, 0);
    return usb_bulk(dev, false, tx, (uint32_t)n);
}

static int p_acl(const uint8_t *p, int n)
{
    if (!dev || n > (int)sizeof tx) return -1;
    memcpy(tx, p, (size_t)n);
    return acl_enviar(n) < 0 ? -1 : 0;
}

static uint32_t p_ms(void) { return relogio_tiques() * (1000u / TIQUES_POR_SEGUNDO); }

static void p_registro(const char *t) { klog("%s\n", t); }

/* Un archivo en un volumen montado, creándolo (modelo de area_trabalho.c). */
static int escrever_montado(const char *caminho, const char *rel_pasta, const void *dados, uint32_t n)
{
    const char *rd;
    montagem_t *m = montagem_de(caminho, &rd);
    if (!m) return ERRO_NAO_EXISTE;
    if (m->opcoes & MONTAR_SO_LEITURA) return ERRO_SO_LEITURA;
    arq_montado_t *a = kcalloc(sizeof(arq_montado_t) + m->fs->tam_arq);
    if (!a) return ERRO_SEM_MEMORIA;
    trava_pegar(&trava_fs);
    if (rel_pasta && m->fs->criar_pasta) m->fs->criar_pasta(m->priv, rel_pasta);
    uint32_t tam = 0;
    int r = m->fs->abrir(m->priv, rd, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR, a->dados, &tam);
    if (r >= 0) {
        r = m->fs->escrever(m->priv, a->dados, 0, dados, n, &tam);
        if (r >= 0 && m->fs->sincronizar) m->fs->sincronizar(m->priv, a->dados);
        m->fs->fechar(m->priv, a->dados);
    }
    trava_soltar(&trava_fs);
    kfree(a);
    return r;
}

static void p_guardar(const char *t, int n)
{
    if (montagem_da_raiz()) {   /* D379: /etc está en la raíz en disco */
        int r = escrever_montado(CONF_RAM, "etc", t, (uint32_t)n);
        if (r < 0) klog("[BT] no se pudieron guardar las claves en /etc (%d)\n", r);
    } else {
        no_t *x = vfs_achar(CONF_RAM);
        if (x) vfs_truncar(x);
        else if (vfs_criar(CONF_RAM, TIPO_ARQUIVO, &x) < 0) x = NULL;
        if (x && n) vfs_escrever(x, 0, t, (uint32_t)n);
    }
    if (conf_sistema_montada() && !conf_sistema_na_raiz()) {
        int r = escrever_montado(CONF_DISCO, "etc", t, (uint32_t)n);
        if (r < 0) klog("[BT] no se pudieron guardar las claves en SAGUI-CONF (%d)\n", r);
    } else {
        klog("[BT] sin SAGUI-CONF: las claves solo duran hasta apagar\n");
    }
}

static int p_hid_conectar(int tipo, const uint8_t *d, int n) { return hid_bt_conectar(tipo, d, n); }
static void p_teclado(const uint8_t *r, int n) { hid_bt_teclado(r, n); }
static void p_raton(const uint8_t *r, int n, bool boot) { hid_bt_raton(r, n, boot); }
static void p_soltar(int tipo) { hid_bt_soltar(tipo); }

/* D411: firmware de los controladores que lo piden (Broadcom, Realtek, Atheros). Experimental. */
#define FW_RUTA "/lib/firmware/"

/* D516: la tarea «bluetooth» arranca al enumerar el USB, antes de que se monte la raíz: en las imágenes con
 * particiones /lib/firmware está en SAGUI-RAIZ, no en el ramdisk (lo mismo que el AIC8800, D515). La primera vez que
 * falta un fichero se espera (durmiendo, en esta tarea: no frena el arranque) a que haya raíz montada, hasta 60 s;
 * después ya no se espera más (si sigue faltando, falta de verdad). Vale para Intel, Broadcom, Realtek y Atheros. */
static bool fw_raiz_esperada;

static void dormir_ms(uint32_t ms)
{
    uint32_t t = ms * TIQUES_POR_SEGUNDO / 1000;
    processo_atual()->acordar_em = relogio_tiques() + (t ? t : 1);
    int_desliga();
    bloquear(&canal);
    ceder();
    int_liga();
}

static void firmware_esperar_raiz(const char *ruta)
{
    if (fw_raiz_esperada) return;
    fw_raiz_esperada = true;
    if (montagem_da_raiz()) return;
    klog("[BT] %s aún no está (¿la raíz sin montar?): se espera hasta 60 s a que se monte\n", ruta);
    uint32_t t0 = relogio_tiques();
    for (int e = 0; e < 120 && !montagem_da_raiz() && !vfs_existe_arquivo(ruta); e++) {
        dormir_ms(500);
        if (!dev) return;   /* se retiró mientras tanto */
    }
    klog("[BT] espera del firmware: %u ms, raíz %s\n", (relogio_tiques() - t0) * (1000u / TIQUES_POR_SEGUNDO),
         montagem_da_raiz() ? "montada" : "sin montar (imagen sin particiones)");
}

static int p_firmware(const char *nome, const uint8_t **d, int *n)
{
    char ruta[96];
    uint8_t *buf;
    uint32_t tam;
    if (txt_tamanho(nome) + sizeof FW_RUTA >= sizeof ruta) return -1;
    snformatar(ruta, sizeof ruta, FW_RUTA "%s", nome);
    if (!vfs_existe_arquivo(ruta)) firmware_esperar_raiz(ruta);
    if (!vfs_existe_arquivo(ruta) || vfs_ler_inteiro(ruta, &buf, &tam) < 0 || !tam) return -1;
    *d = buf;
    *n = (int)tam;
    return 0;
}

static void p_firmware_liberar(const uint8_t *d) { kfree((void *)d); }

static int p_usb_vendor(uint8_t tipo, uint8_t pedido, uint16_t valor, uint16_t indice, void *d, int n)
{
    if (!dev || n < 0 || n > (int)sizeof tx) return -1;
    if (!(tipo & 0x80) && n) memcpy(tx, d, (size_t)n);
    int r = usb_controle(dev, tipo, pedido, valor, indice, n ? tx : NULL, (uint16_t)n);
    if (r >= 0 && (tipo & 0x80) && n) memcpy(d, tx, (size_t)n);
    return r;
}

static int p_usb_bulk(const void *d, int n)
{
    if (!dev || n < 0 || n > (int)sizeof tx) return -1;
    memcpy(tx, d, (size_t)n);
    return acl_enviar(n) < 0 ? -1 : n;
}

/* D516: Intel en modo cargador: un evento HCI entero del endpoint de interrupción (reensamblado) o del bulk de
 * entrada (allí llega entero). Sondea con pausas cortas y cede la CPU; vuelve a los «ms» como mucho. */
static uint8_t ee_buf[272];
static int ee_n;
static int ler_int(uint8_t *b, int max);

static int p_evento_esperar(uint8_t *ev, int max, uint32_t ms)
{
    uint32_t fim = p_ms() + ms;
    int erros = 0;
    for (;;) {
        if (!dev) return -1;
        uint8_t b[64];
        int n = ler_int(b, sizeof b);
        if (n < 0 && ++erros > 100) return -1;
        for (int i = 0; i < n; i++) {
            if (ee_n >= (int)sizeof ee_buf) ee_n = 0;
            ee_buf[ee_n++] = b[i];
        }
        if (ee_n >= 2 && ee_n >= 2 + ee_buf[1]) {
            int t = 2 + ee_buf[1];
            int k = t < max ? t : max;
            memcpy(ev, ee_buf, (size_t)k);
            memmove(ee_buf, ee_buf + t, (size_t)(ee_n - t));
            ee_n -= t;
            return k;
        }
        if (!sin_acl && rx_h >= 0) {
            bool u = dev->tipo_ctl == USB_UHCI;
            int m = acl_in ? usb_rx_ler_ep(dev, rx_h, acl_in, rx, sizeof rx) : u ? uhci_rx_ler(rx_h, rx, sizeof rx) : usb_rx_ler(dev, rx_h, rx, sizeof rx);
            if (m >= 2 && 2 + rx[1] <= m) {
                int k = 2 + rx[1] < max ? 2 + rx[1] : max;
                memcpy(ev, rx, (size_t)k);
                return k;
            }
        }
        if ((int32_t)(p_ms() - fim) >= 0) return 0;
        for (int i = 0; i < 64; i++) porta_pausa();   /* ~64 us */
        ceder();
    }
}

static bt_plat_t plat = {
    .enviar_cmd = p_cmd, .enviar_acl = p_acl, .ms = p_ms, .guardar = p_guardar,
    .hid_conectar = p_hid_conectar, .teclado = p_teclado, .raton = p_raton, .soltar_entrada = p_soltar,
    .registro = p_registro,
    .firmware = p_firmware, .firmware_liberar = p_firmware_liberar,
    .usb_vendor = p_usb_vendor, .usb_bulk_salida = p_usb_bulk,
    .evento_esperar = p_evento_esperar,
};

/* ------------------------------------------------------------ transporte */

static int ler_int(uint8_t *b, int max)
{
    if (dev->tipo_ctl == USB_XHCI) return xhci_int_ler(dev, dev->ep_int, b, max);
    return usb_int_ler(dev, int_h, b, max);
}

/* Un paquete del endpoint de eventos: reensambla por la longitud que dice el segundo byte. */
static void evento_paquete(const uint8_t *b, int n)
{
    uint32_t ahora = relogio_tiques();
    if (ev_n && ahora - ev_t > 20) ev_n = 0;   /* un resto de un evento que nunca acabó */
    ev_t = ahora;
    for (int i = 0; i < n; i++) {
        if (ev_n >= (int)sizeof ev_buf) { ev_n = 0; return; }
        ev_buf[ev_n++] = b[i];
        if (ev_n == 2) ev_esperado = 2 + ev_buf[1];
        if (ev_n >= 2 && ev_n >= ev_esperado) {
            bt_hci_evento(ev_buf, ev_esperado);
            ev_n = 0;
            if (i + 1 < n) { evento_paquete(b + i + 1, n - i - 1); return; }   /* otro evento pegado */
        }
    }
}

/* UHCI: trozo del flujo bulk de entrada. Un paquete ACL es cabecera (manejador 2, longitud 2) y datos;
 * llega partido en paquetes USB de 64 bytes y, si mide un múltiplo de 64, sin paquete corto al final:
 * se corta por la longitud. */
static void acl_fluxo(const uint8_t *b, int n)
{
    uint32_t ahora = relogio_tiques();
    if (acl_n && ahora - acl_t > 50) { acl_n = 0; acl_descartados++; }   /* resto de un paquete que no acabó */
    acl_t = ahora;
    while (n > 0) {
        int falta = acl_n < 4 ? 4 - acl_n : 4 + (int)bt_le16(acl_buf + 2) - acl_n;
        int k = n < falta ? n : falta;
        memcpy(acl_buf + acl_n, b, (size_t)k);
        acl_n += k; b += k; n -= k;
        if (acl_n == 4 && 4 + (int)bt_le16(acl_buf + 2) > (int)sizeof acl_buf) {   /* longitud imposible: se pierde el paso */
            if (++acl_descartados <= 5) klog("[BT] paquete ACL imposible (%u bytes): se descarta lo recibido\n", bt_le16(acl_buf + 2));
            acl_n = 0;
            return;
        }
        if (acl_n >= 4 && acl_n == 4 + (int)bt_le16(acl_buf + 2)) {
            bt_hci_acl_entrada(acl_buf, acl_n);
            acl_n = 0;
        }
    }
}

static void abrir_dispositivo(usb_disp_t *d)
{
    ev_n = 0;
    acl_n = 0;
    if (!d->ep_int) { klog("[BT] el controlador no tiene endpoint de eventos\n"); return; }
    if (d->tipo_ctl == USB_XHCI) {
        if (xhci_int_armar(d, d->ep_int, d->mps_int > 64 ? 64 : d->mps_int) < 0) { klog("[BT] no se pudo armar el endpoint de eventos\n"); return; }
    } else {
        int_h = usb_int_abrir(d, d->ep_int, d->mps_int);
        if (int_h < 0) { klog("[BT] sin sitio en la lista periodica para los eventos\n"); return; }
    }
    sin_acl = false;
    acl_in = acl_out = 0;
    if (d->wifi && d->n_extra) {   /* D499: compuesto (AIC8800): los bulk de la interfaz que no es la del Wi-Fi */
        for (int i = 0; i < d->n_extra && i < USB_MAX_EXTRA; i++) {
            if (d->extra[i].interface == d->interface) continue;
            if ((d->extra[i].ep & 0x80) && !acl_in) acl_in = d->extra[i].ep;
            if (!(d->extra[i].ep & 0x80) && !acl_out) acl_out = d->extra[i].ep;
        }
        klog("[BT] compuesto: eventos por el endpoint %x, ACL por %x/%x\n", d->ep_int, acl_in, acl_out);
        if (!acl_in || !acl_out) { klog("[BT] sin endpoints bulk en la interfaz del Bluetooth\n"); sin_acl = true; }
    }
    if (sin_acl) { }
    else if (!acl_in && (!d->ep_entrada || !d->ep_saida)) { klog("[BT] sin endpoints bulk\n"); sin_acl = true; }
    else {
        if (!rx_buf) {
            uint32_t b = memfisica_alocar_seguidas(8);   /* dentro, 16 KB alineados a 16 KB: no cruzan 64 KB */
            if (b) rx_buf = (b + 0x3FFFu) & ~0x3FFFu;
        }
        if (acl_in) rx_h = rx_buf ? usb_rx_abrir_ep(d, acl_in, rx_buf, RX_TAM) : USB_ERRO;   /* D499 */
        else if (d->tipo_ctl == USB_UHCI) rx_h = uhci_rx_abrir(d, d->ep_entrada, d->mps_entrada);   /* D389 */
        else rx_h = rx_buf ? usb_rx_abrir(d, rx_buf, RX_TAM) : USB_ERRO;
        if (rx_h < 0) {
            sin_acl = true;
            klog("[BT] sin recepcion ACL en este controlador USB (%s): solo se podra buscar\n", usb_nome_ctl(d->tipo_ctl));
        }
    }
    dev = d;
    d->bt = true;
    if (!gestor_listo) {
        gestor_listo = true;
        bt_g_iniciar();
        uint8_t *txt;
        uint32_t tam;
        if (vfs_existe_arquivo(CONF_RAM) && vfs_ler_inteiro(CONF_RAM, &txt, &tam) >= 0) {
            bt_g_carregar((const char *)txt, (int)(tam > BT_CONF_MAX ? BT_CONF_MAX : tam));
            kfree(txt);
        }
    }
    klog("[BT] controlador %s %s (%04x:%04x) por %s: iniciando\n", d->fabricante, d->produto, d->id_fabricante,
         d->id_produto, usb_nome_ctl(d->tipo_ctl));
    plat.usb_vid = d->id_fabricante;
    plat.usb_pid = d->id_produto;
    /* D411: los Atheros (ath3k) se cargan antes del HCI por peticiones de fabricante. Si cargaron algo el
     * dispositivo se reenumera y esta instancia desaparece; si en 3 s no pasa, se sigue con el HCI. */
    if (bt_ath_cargar(&plat) > 0) {
        ath_pend = true;
        ath_hasta = relogio_tiques() + 3 * TIQUES_POR_SEGUNDO;
        klog("[BT] Atheros: firmware cargado, esperando a que el dispositivo se reenumere\n");
        return;
    }
    sem_hci = false;
    ee_n = 0;
    if (bt_intel_eh(plat.usb_vid, plat.usb_pid)) {   /* D516: el firmware de Intel antes del HCI (bloquea unos segundos) */
        klog("[BT] Intel %04x:%04x: comprobando el firmware (D516, EXPERIMENTAL)\n", plat.usb_vid, plat.usb_pid);
        int r = bt_intel_cargar(&plat);
        if (r < 0) {
            char m[96];
            snformatar(m, sizeof m, "Intel: %s", bt_intel_estado());
            klog("[BT] hci%d: sin firmware: %s\n", ads.ativo, m);
            sem_hci = true;
            bt_g_set_estado_adaptador(BT_FALHOU);
            bt_g_erro(m);
            return;
        }
        klog("[BT] Intel: %s\n", bt_intel_estado());
    }
    bt_hci_iniciar(&plat);
}

static void cerrar_dispositivo(void)
{
    for (int i = 0; i < bt_n_disp(); i++) {
        const bt_disp_t *x = bt_disp(i);
        if (x && x->estado == BT_D_CONECTADO) hid_bt_soltar(x->tipo);
    }
    bt_g_adaptador_retirado();
    if (dev) {
        if (dev->tipo_ctl != USB_XHCI && int_h >= 0) usb_int_fechar(dev, int_h);
        if (rx_h >= 0 && dev->tipo_ctl == USB_EHCI) usb_rx_fechar(dev, rx_h);
        if (rx_h >= 0 && dev->tipo_ctl == USB_UHCI) uhci_rx_fechar(rx_h);
    }
    int_h = rx_h = -1;
    ath_pend = false;
    sem_hci = false;
    dev = NULL;
    f_cnt = f_cab = 0;
}

static void atender_pedidos(void)
{
    while (f_cnt) {
        pedido_t p = fila[f_cab];
        f_cab = (f_cab + 1) % FILA_MAX;
        f_cnt--;
        switch (p.op) {
        case BT_BUSCAR: bt_buscar(); break;
        case BT_EMPAREJAR: bt_conectar(p.arg, true); break;
        case BT_CONECTAR: bt_conectar(p.arg, false); break;
        case BT_DESCONECTAR: bt_desconectar(p.arg); break;
        case BT_OLVIDAR: bt_esquecer(p.arg); break;
        case BT_CONFIRMAR: bt_confirmar(p.arg != 0); break;
        case BT_ENERGIA: bt_energia(p.arg != 0); break;
        }
    }
}

/* D516: hay otro controlador esperando la pila. */
static bool hay_esperando(void)
{
    for (int i = 0; i < BT_MAX_ADAPT; i++) if (ads.v[i].estado == BTAD_ESPERA) return true;
    return false;
}

/* D516: sin activo, el siguiente que espera pasa a serlo (la tarea lo abre). */
static void ativar_proximo(void)
{
    bool i0 = int_salva_desliga();
    int i = bt_ad_proximo(&ads);
    if (i >= 0) {
        bt_ad_ativar(&ads, i);
        dev_novo = (usb_disp_t *)ads.v[i].chave;
    }
    int_restaura(i0);
    if (i >= 0) klog("[BT] hci%d (%s) pasa a ser el controlador activo\n", i, ads.v[i].nome);
}

static void tarea_bt(void *arg)
{
    (void)arg;
    for (;;) {
        if (retirado) { retirado = false; cerrar_dispositivo(); ativar_proximo(); }
        if (usar_pend >= 0) {   /* D516: «bluetooth usar N» */
            int i = usar_pend;
            usar_pend = -1;
            if (bt_ad_escolher(&ads, i) == 0) {
                klog("[BT] se pasa a hci%d (%s) a peticion\n", i, ads.v[i].nome);
                if (dev) cerrar_dispositivo();
                bool i0 = int_salva_desliga();
                bt_ad_ativar(&ads, i);
                dev_novo = (usb_disp_t *)ads.v[i].chave;
                int_restaura(i0);
            }
        }
        if (dev_novo) {
            usb_disp_t *d = dev_novo;
            dev_novo = NULL;
            if (d->usado) abrir_dispositivo(d);
        }
        if (dev && !ath_pend && hay_esperando()) {   /* D516: el activo falló y hay otro: se pasa al siguiente */
            bt_info_t bi;
            bt_g_info(&bi);
            if (bi.estado == BT_FALHOU) {
                klog("[BT] hci%d fallo (%s): se pasa al siguiente controlador\n", ads.ativo, bi.erro);
                bool i0 = int_salva_desliga();
                bt_ad_falhou(&ads, bi.erro);
                int_restaura(i0);
                cerrar_dispositivo();
                ativar_proximo();
                continue;
            }
        }
        if (dev && ath_pend && (int32_t)(relogio_tiques() - ath_hasta) >= 0) {
            ath_pend = false;
            klog("[BT] Atheros: el dispositivo no se reenumero: se inicia el HCI\n");
            bt_hci_iniciar(&plat);
        }
        if (dev && !ath_pend && !sem_hci) {
            uint8_t b[64];
            for (int k = 0; k < 8; k++) {
                int n = ler_int(b, sizeof b);
                if (n < 0) { if (++errores_int == 50) klog("[BT] el controlador no responde (eventos)\n"); break; }
                if (n == 0) break;
                errores_int = 0;
                evento_paquete(b, n);
            }
            if (!sin_acl) {
                for (int k = 0; k < 8; k++) {
                    bool u = dev->tipo_ctl == USB_UHCI;
                    int n = acl_in ? usb_rx_ler_ep(dev, rx_h, acl_in, rx, sizeof rx) :
                            u ? uhci_rx_ler(rx_h, rx, sizeof rx) : usb_rx_ler(dev, rx_h, rx, sizeof rx);
                    if (n < 0) { if (++errores_acl == 50) klog("[BT] el controlador no responde (ACL)\n"); break; }
                    if (n == 0) break;
                    errores_acl = 0;
                    if (u) acl_fluxo(rx, n);
                    else bt_hci_acl_entrada(rx, n);
                }
            }
            atender_pedidos();
            bt_hci_tic();
            bt_l2cap_tic();
            bt_g_tic();
            hid_bt_tic();
            uint8_t l;
            if (hid_bt_leds(&l))
                for (int i = 0; i < bt_n_disp(); i++) {
                    const bt_disp_t *x = bt_disp(i);
                    if (x && x->estado == BT_D_CONECTADO && x->canal_int >= 0 && (x->tipo == BT_T_TECLADO || x->tipo == BT_T_COMBO))
                        bt_hid_leds(x->canal_int, l);
                }
        }
        int_desliga();
        if (dev || dev_novo) processo_atual()->acordar_em = relogio_tiques() + 1;
        bloquear(&canal);
        ceder();
        int_liga();
    }
}

/* D516: un controlador más en la lista (hciN). Si no hay activo, se activa; si no, espera (y no se toca: ni firmware
 * ni HCI). Devuelve true si queda atendido aquí (también si ya estaba en la lista). */
static bool registrar(usb_disp_t *d, bool composto)
{
    if (!tarea_creada) { tarea_creada = true; tarefa_kernel("bluetooth", tarea_bt, NULL); }
    char nome[40];
    snformatar(nome, sizeof nome, "%s %s", d->fabricante, d->produto);
    bool i0 = int_salva_desliga();
    int i = bt_ad_juntar(&ads, d, d->id_fabricante, d->id_produto, composto, nome);
    bool activar = i >= 0 && ads.ativo < 0 && !dev_novo;
    if (activar) { bt_ad_ativar(&ads, i); dev_novo = d; }
    int_restaura(i0);
    if (i == -1) return true;   /* el mismo dispositivo otra vez: no se registra dos veces */
    if (i == -2) { klog("[BT] ya hay %d controladores: %04x:%04x no se usa\n", BT_MAX_ADAPT, d->id_fabricante, d->id_produto); return true; }
    d->bt = true;
    const char *fw = bt_intel_eh(d->id_fabricante, d->id_produto) ? ", firmware Intel" :
                     bt_ath_tipo(d->id_fabricante, d->id_produto) ? ", firmware Atheros" : "";
    if (activar) klog("[BT] hci%d: %s (%04x:%04x)%s%s: es el activo\n", i, nome, d->id_fabricante, d->id_produto, composto ? ", compuesto" : "", fw);
    else klog("[BT] hci%d: %s (%04x:%04x)%s%s: espera (activo hci%d; «bluetooth usar %d» para cambiar)\n", i, nome, d->id_fabricante,
              d->id_produto, composto ? ", compuesto" : "", fw, ads.ativo, i);
    acordar(&canal);
    return true;
}

/* D499: el Bluetooth de un compuesto que ya tiene el Wi-Fi (el AIC8800): lo pide wifi.c. */
bool bt_usb_reconhecer_composto(usb_disp_t *d)
{
    if (!d->ep_int) { klog("[BT] %04x:%04x sin endpoint de eventos: el Bluetooth no se usa\n", d->id_fabricante, d->id_produto); return false; }
    klog("[BT] controlador Bluetooth USB (compuesto): %s %s (%04x:%04x)\n", d->fabricante, d->produto, d->id_fabricante, d->id_produto);
    return registrar(d, true);
}

bool bt_usb_reconhecer(usb_disp_t *d)
{
    if (d->classe != 0xE0 || d->subclasse != 0x01 || d->protocolo != 0x01) return false;
    klog("[BT] controlador Bluetooth USB: %s %s (%04x:%04x)\n", d->fabricante, d->produto, d->id_fabricante, d->id_produto);
    return registrar(d, false);
}

void bt_usb_retirado(usb_disp_t *d)
{
    bool i0 = int_salva_desliga();
    int i = bt_ad_achar(&ads, d);
    if (i >= 0) bt_ad_retirar(&ads, d);
    bool era_novo = d == dev_novo;
    if (era_novo) dev_novo = NULL;
    int_restaura(i0);
    if (i >= 0) klog("[BT] hci%d retirado\n", i);
    if (era_novo) { ativar_proximo(); acordar(&canal); return; }
    if (d != dev) return;
    klog("[BT] controlador retirado\n");
    retirado = true;
    dev = NULL;   /* nada más toca el USB; la tarea limpia el resto (y activa el siguiente) */
    acordar(&canal);
}

int bt_relatorio(char *s, int max)
{
    bt_info_t i;
    if (!dev && !gestor_listo) return 0;
    bt_g_info(&i);
    int k = snformatar(s, (size_t)max, "Bluetooth: %s, %u ordenes/eventos, %u ACL recibidos, %u ACL enviados%s\n",
                       i.estado == BT_PRONTO ? "listo" : i.estado == BT_APAGADO ? "apagado" : i.estado == BT_INICIANDO ? "iniciando" :
                       i.estado == BT_FALHOU ? "con fallo" : "sin controlador", i.eventos, i.acl_rx, i.acl_tx,
                       sin_acl && dev ? " (sin recepcion ACL)" : "");
    uint32_t pq, er;
    if (dev && dev->tipo_ctl == USB_UHCI && rx_h >= 0 && uhci_rx_info(rx_h, &pq, &er) && k < max - 100)
        k += snformatar(s + k, (size_t)(max - k), "Bluetooth: ACL por UHCI, %u paquetes USB, %u errores, %u descartados\n", pq, er,
                        acl_descartados);
    for (int j = 0; j < bt_n_disp() && k < max - 80; j++) {
        const bt_disp_t *x = bt_disp(j);
        if (x->estado == BT_D_CONECTADO)
            k += snformatar(s + k, (size_t)(max - k), "Bluetooth: %s conectado\n", x->nome);
    }
    return k;
}

/* ------------------------------------------------------------ SIS_BLUETOOTH */

static info_bt_t v_info;
static disp_bt_t v_disp[BT_MAX_DISP];

static void llenar_info(void)
{
    bt_info_t i;
    memset(&v_info, 0, sizeof v_info);
    bt_g_info(&i);
    v_info.estado = dev || dev_novo || gestor_listo ? i.estado : BTA_SEM_ADAPTADOR;
    if (!dev && !dev_novo) v_info.estado = BTA_SEM_ADAPTADOR;
    if (dev)
        snformatar(v_info.chip, sizeof v_info.chip, "%s (%04x:%04x)", dev->produto, dev->id_fabricante, dev->id_produto);
    for (int k = 0; k < 6; k++) v_info.addr[k] = i.addr[5 - k];
    v_info.buscando = i.buscando;
    v_info.energia = i.energia;
    v_info.conf_modo = i.conf_modo;
    v_info.conf_disp = i.conf_disp;
    v_info.n_disp = (unsigned char)bt_n_disp();
    v_info.conf_num = i.conf_num;
    v_info.hci_ver = i.hci_ver;
    v_info.lmp_ver = i.lmp_ver;
    v_info.fabricante = i.fabricante;
    v_info.acl_mtu = i.acl_mtu;
    v_info.acl_num = i.acl_num;
    v_info.eventos = i.eventos;
    v_info.acl_rx = i.acl_rx;
    v_info.acl_tx = i.acl_tx;
    v_info.erros_hci = i.erros_hci;
    if (dev && sin_acl && !i.erro[0]) bt_copia(v_info.erro, "este controlador USB no recibe datos ACL: solo se puede buscar", sizeof v_info.erro);
    else bt_copia(v_info.erro, i.erro, sizeof v_info.erro);
}

static int encolar(int op, int arg)
{
    if (f_cnt >= FILA_MAX) return ERRO_OCUPADO;
    fila[(f_cab + f_cnt++) % FILA_MAX] = (pedido_t){ op, arg };
    acordar(&canal);
    return 0;
}

int32_t sis_bluetooth(uint32_t op, uint32_t a, uint32_t b, uint32_t c, uint32_t d_)
{
    (void)c; (void)d_;
    switch (op) {
    case BT_ESTADO: {
        uint32_t tam = (b && b < sizeof(info_bt_t)) ? b : sizeof(info_bt_t);
        if (!usuario_ok((void *)a, tam, true)) return ERRO_ENDERECO;
        bool i0 = int_salva_desliga();
        llenar_info();
        memcpy((void *)a, &v_info, tam);
        int_restaura(i0);
        return dev || dev_novo ? 0 : ERRO_NAO_EXISTE;
    }
    case BT_DISPOSITIVOS: {
        uint32_t n = b > BT_MAX_DISP ? BT_MAX_DISP : b;
        if (!usuario_ok((void *)a, n * sizeof(disp_bt_t), true)) return ERRO_ENDERECO;
        bool i0 = int_salva_desliga();
        uint32_t k = 0;
        for (; k < n && (int)k < bt_n_disp(); k++) {
            const bt_disp_t *x = bt_disp((int)k);
            disp_bt_t *o = &v_disp[k];
            memset(o, 0, sizeof *o);
            for (int j = 0; j < 6; j++) o->addr[j] = x->addr[5 - j];
            o->estado = x->estado;
            o->tipo = x->tipo;
            o->pareado = x->tem_chave;
            o->visto = x->visto;
            o->rssi = x->rssi;
            o->clase = x->clase;
            bt_copia(o->nome, x->nome, sizeof o->nome);
            bt_copia(o->erro, x->erro, sizeof o->erro);
        }
        memcpy((void *)a, v_disp, k * sizeof(disp_bt_t));
        int_restaura(i0);
        return (int32_t)k;
    }
    case BT_ADAPTADORES: {   /* D516 */
        uint32_t n = b > BT_MAX_ADAPT ? BT_MAX_ADAPT : b;
        if (!usuario_ok((void *)a, n * sizeof(adapt_bt_t), true)) return ERRO_ENDERECO;
        static adapt_bt_t va[BT_MAX_ADAPT];
        bool i0 = int_salva_desliga();
        uint32_t k = 0;
        for (int j = 0; j < BT_MAX_ADAPT && k < n; j++) {
            const bt_ad_t *x = &ads.v[j];
            if (x->estado == BTAD_LIVRE) continue;
            adapt_bt_t *o = &va[k++];
            memset(o, 0, sizeof *o);
            o->numero = (unsigned char)j;
            o->estado = x->estado;
            o->composto = x->composto;
            o->vid = x->vid;
            o->pid = x->pid;
            bt_copia(o->nome, x->nome, sizeof o->nome);
            bt_copia(o->motivo, x->motivo, sizeof o->motivo);
        }
        memcpy((void *)a, va, k * sizeof(adapt_bt_t));
        int_restaura(i0);
        return (int32_t)k;
    }
    case BT_USAR:   /* D516: la tarea cierra el activo y abre ese */
        if (bt_ad_escolher(&ads, (int)a) < 0) return ERRO_INVALIDO;
        usar_pend = (int)a;
        acordar(&canal);
        return 0;
    case BT_BUSCAR: case BT_EMPAREJAR: case BT_CONECTAR: case BT_DESCONECTAR: case BT_OLVIDAR: case BT_CONFIRMAR: case BT_ENERGIA:
        break;
    default:
        return ERRO_INVALIDO;
    }
    if (!dev) return ERRO_NAO_EXISTE;
    bool i0 = int_salva_desliga();
    bt_info_t i;
    bt_g_info(&i);
    int r = 0;
    if (i.estado != BT_PRONTO && i.estado != BT_APAGADO) r = ERRO_OCUPADO;
    else if (op == BT_ENERGIA) r = encolar(BT_ENERGIA, (int)a != 0);
    else if (i.estado == BT_APAGADO) r = ERRO_OCUPADO;
    else if (op == BT_BUSCAR || op == BT_CONFIRMAR) r = encolar((int)op, (int)a);
    else if ((int)a < 0 || (int)a >= bt_n_disp()) r = ERRO_INVALIDO;
    else r = encolar((int)op, (int)a);
    int_restaura(i0);
    return r;
}
