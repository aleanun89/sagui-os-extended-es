/* aic8800_logica.h - la parte pura del pincho Wi-Fi 6 + Bluetooth Aicsemi AIC8800D80
 * («88M80», D499, EXPERIMENTAL).
 *
 * El pincho pasa por tres identidades USB:
 *   1. 1111:1111, CD virtual con el driver de Windows (BOT, INQUIRY «LGX» / «WIFI6»).
 *      Se cambia con una orden SCSI de fabricante de 16 bytes: FD 00 .. 00 F2
 *      (github.com/olamellberg/AIC8800D80, MIT, ingeniería inversa de Usb_Driver.dll);
 *   2. a69c:8d80, la ROM de arranque: una interfaz ff/ff/ff con un bulk de salida y uno
 *      de entrada. Se le hablan mensajes «DBG» de RivieraWaves (leer/escribir memoria,
 *      escribir bloques, arrancar) y se le cargan el parche del Bluetooth y el firmware
 *      FullMAC (aic_load_fw del driver de Linux);
 *   3. a69c:8d81 (Wi-Fi + Bluetooth) o a69c:8d83 (solo Wi-Fi): el firmware ya corre y
 *      vuelve a enumerarse; el Wi-Fi es FullMAC (el firmware hace la MLME) y el Bluetooth
 *      es HCI estándar (e0/01/01).
 *
 * Aquí, sin acceso al hardware (para probarlo en el anfitrión con el mismo código que
 * compila el kernel: tests/recursos/aic8800_anfitriao.c y tools/aic8800_usbfs.c):
 *   - las identidades USB y cómo distinguir el CD virtual de este pincho del de los Realtek;
 *   - el formato de los mensajes por USB (cabecera de 4 bytes + lmac_msg) y el desglose
 *     de una transferencia de recepción (varios paquetes, de datos o de configuración);
 *   - la tabla de parches del Bluetooth (fw_patch_table_*.bin);
 *   - la secuencia entera de carga del firmware de la ROM, sobre un transporte abstracto
 *     (aic_es_t): el kernel le pone usb_bulk y el anfitrión usbfs o un chip simulado.
 *
 * Valores y secuencias leídos en el driver aic8800 de Aicsemi para Linux (GPL-2.0,
 * github.com/radxa-pkg/aic8800, src/USB/driver_fw/drivers/aic8800: aic_load_fw/
 * aic_compat_8800d80.c, aicbluetooth.c, aicbluetooth_cmds.[ch], aic_txrxif.c); el
 * código es propio (docs/terceros.md). Nada del firmware está en git (D499). */
#ifndef SAGUI_AIC8800_LOGICA_H
#define SAGUI_AIC8800_LOGICA_H
#ifdef SAGUI_KERNEL
#include "tipos.h"
#include "texto.h"
#else
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#endif

#ifndef AIC_LOG
#define AIC_LOG(...) do { } while (0)
#endif

/* ---------------------------------------------------------- identidades USB */

#define AIC_VID          0xA69C
#define AIC_PID_ROM      0x8D80   /* AIC8800D80: ROM de arranque, espera el firmware */
#define AIC_PID_D40_ROM  0x8D40   /* AIC8800D40: el mismo chip con menos antenas (misma carga) */
#define AIC_PID_FMAC     0x8D81   /* firmware en marcha: Wi-Fi + Bluetooth (3 interfaces) */
#define AIC_PID_FMAC_D41 0x8D41
#define AIC_PID_FMAC_WL  0x8D83   /* firmware en marcha sin el Bluetooth (1 interfaz) */
#define AIC_VID_CD       0x1111   /* el CD virtual (lo comparten algunos Realtek) */
#define AIC_PID_CD       0x1111

enum { AIC_NINGUNO = 0, AIC_ROM, AIC_FMAC };

static inline int aic_identidade(uint16_t vid, uint16_t pid)
{
    if (vid != AIC_VID) return AIC_NINGUNO;
    if (pid == AIC_PID_ROM || pid == AIC_PID_D40_ROM) return AIC_ROM;
    if (pid == AIC_PID_FMAC || pid == AIC_PID_FMAC_D41 || pid == AIC_PID_FMAC_WL) return AIC_FMAC;
    return AIC_NINGUNO;
}

static inline bool aic_contem(const char *s, const char *p)
{
    if (!s || !p || !*p) return false;
    for (; *s; s++) {
        const char *a = s, *b = p;
        while (*a && *b) {
            char x = *a, y = *b;
            if (x >= 'a' && x <= 'z') x = (char)(x - 32);
            if (y >= 'a' && y <= 'z') y = (char)(y - 32);
            if (x != y) break;
            a++; b++;
        }
        if (!*b) return true;
    }
    return false;
}

/* El CD virtual 1111:1111 de este pincho: fabricante «AIC» o «AIC MSC», producto «88M80»;
 * en el INQUIRY, «LGX» / «WIFI6». Los Realtek con el mismo VID:PID siguen con la
 * expulsión de siempre (1E/1B): esta no les sirve a ellos ni la suya a este. */
static inline bool aic_cd_por_cadenas(const char *fabricante, const char *produto)
{
    return aic_contem(fabricante, "AIC") || aic_contem(produto, "88M80") || aic_contem(produto, "AIC");
}
static inline bool aic_cd_por_inquiry(const uint8_t *q, uint32_t n)
{
    if (n < 32) return false;
    char fab[9], prod[17];
    memcpy(fab, q + 8, 8); fab[8] = 0;
    memcpy(prod, q + 16, 16); prod[16] = 0;
    return aic_contem(fab, "LGX") || aic_contem(prod, "WIFI6");
}
/* La orden de cambio de modo y su CBW (sin fase de datos). */
static inline uint32_t aic_cbw_troca(uint8_t cbw[31], uint32_t tag)
{
    memset(cbw, 0, 31);
    cbw[0] = 'U'; cbw[1] = 'S'; cbw[2] = 'B'; cbw[3] = 'C';
    cbw[4] = (uint8_t)tag; cbw[5] = (uint8_t)(tag >> 8); cbw[6] = (uint8_t)(tag >> 16); cbw[7] = (uint8_t)(tag >> 24);
    cbw[14] = 16;            /* bCBWCBLength */
    cbw[15] = 0xFD;          /* orden de fabricante */
    cbw[30] = 0xF2;          /* «Set_CS1_0»: pasar al modo Wi-Fi */
    return 31;
}

/* ---------------------------------------------------------- mensajes */

/* Tareas del firmware (lmac_msg.h) y el remitente «driver». */
#define AIC_TASK_MM    0
#define AIC_TASK_DBG   1
#define AIC_TASK_SCAN  2
#define AIC_TASK_SCANU 4
#define AIC_TASK_ME    5
#define AIC_TASK_SM    6
#define AIC_TASK_DRV   100
#define AIC_MSG(t, i)  ((uint16_t)(((t) << 10) | (i)))
#define AIC_MSG_T(id)  ((id) >> 10)

#define AIC_DBG_MEM_READ_REQ        AIC_MSG(AIC_TASK_DBG, 0)
#define AIC_DBG_MEM_READ_CFM        AIC_MSG(AIC_TASK_DBG, 1)
#define AIC_DBG_MEM_WRITE_REQ       AIC_MSG(AIC_TASK_DBG, 2)
#define AIC_DBG_MEM_WRITE_CFM       AIC_MSG(AIC_TASK_DBG, 3)
#define AIC_DBG_MEM_BLOCK_WRITE_REQ AIC_MSG(AIC_TASK_DBG, 11)
#define AIC_DBG_MEM_BLOCK_WRITE_CFM AIC_MSG(AIC_TASK_DBG, 12)
#define AIC_DBG_START_APP_REQ       AIC_MSG(AIC_TASK_DBG, 13)
#define AIC_DBG_MEM_MASK_WRITE_REQ  AIC_MSG(AIC_TASK_DBG, 17)
#define AIC_DBG_MEM_MASK_WRITE_CFM  AIC_MSG(AIC_TASK_DBG, 18)

/* Tipos de paquete USB (byte 2 de la cabecera). */
#define AIC_USB_DADOS     0x00
#define AIC_USB_CFG       0x10
#define AIC_USB_CFG_RESP  0x11
#define AIC_USB_CFG_CFM   0x12

#define AIC_CAB_USB     4     /* longitud (12 bits) + tipo + 0 */
#define AIC_CAB_MSG     8     /* id, dest, src, param_len (u16 cada uno) */
#define AIC_RX_HWHDR    60    /* cabecera de recepción de una trama de datos */
#define AIC_BLOCO       1024  /* lo que lleva un DBG_MEM_BLOCK_WRITE_REQ */
#define AIC_MSG_MAX     (AIC_CAB_USB + 4 + AIC_CAB_MSG + 8 + AIC_BLOCO)

static inline void aic_p16(uint8_t *b, uint16_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); }
static inline void aic_p32(uint8_t *b, uint32_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); b[2] = (uint8_t)(v >> 16); b[3] = (uint8_t)(v >> 24); }
static inline uint16_t aic_l16(const uint8_t *b) { return (uint16_t)(b[0] | (b[1] << 8)); }
static inline uint32_t aic_l32(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }

/* Un mensaje hacia el firmware (aicwf_set_cmd_tx): [long+4 (12 bits)] [0x11] [0] [4 bytes a
 * cero] [id] [dest] [src=100] [param_len] [parámetros]. Devuelve los bytes a mandar (0 si
 * no cabe). La longitud del primer campo cuenta desde el byte 4. */
static inline uint32_t aic_msg_montar(uint8_t *b, uint32_t max, uint16_t id, uint16_t dest, const void *par, uint16_t npar)
{
    uint32_t len = AIC_CAB_MSG + npar;
    uint32_t total = AIC_CAB_USB + 4 + len;
    if (total > max || len + 4 > 0xFFF) return 0;
    memset(b, 0, AIC_CAB_USB + 4);
    aic_p16(b, (uint16_t)((len + 4) & 0x0FFF));
    b[2] = AIC_USB_CFG_RESP;
    aic_p16(b + 8, id);
    aic_p16(b + 10, dest);
    aic_p16(b + 12, AIC_TASK_DRV);
    aic_p16(b + 14, npar);
    if (npar) memcpy(b + 16, par, npar);
    return total;
}

/* Un paquete de una transferencia de recepción. */
typedef struct {
    uint8_t  tipo;          /* AIC_USB_* (sin el bit 7) */
    const uint8_t *q;       /* desde el principio de su cabecera USB */
    uint32_t n;             /* bytes del paquete (sin el relleno) */
    /* si es un mensaje (AIC_USB_CFG_RESP): */
    uint16_t id, origem, npar;
    const uint8_t *par;
} aic_pacote_t;

/* Siguiente paquete de «b» (aicwf_process_rxframes). Devuelve 1 con *p lleno y *pos
 * avanzado, 0 si no queda nada (longitud 0 o fin) y -1 si el paquete no cabe (basura).
 *   datos: longitud = la de la trama; ocupa longitud + AIC_RX_HWHDR, redondeado a 4;
 *   configuración: longitud desde el byte 4; ocupa longitud redondeada a 4, más 4;
 *     el mensaje (ipc_e2a_msg) empieza en el byte 4: id, dest, src, param_len, un
 *     patrón de 4 bytes y los parámetros. */
static inline int aic_rx_proximo(const uint8_t *b, uint32_t n, uint32_t *pos, aic_pacote_t *p)
{
    uint32_t i = *pos;
    if (i + AIC_CAB_USB > n) return 0;
    uint32_t len = aic_l16(b + i) & 0xFFFF;
    if (len == 0) return 0;
    memset(p, 0, sizeof *p);
    p->q = b + i;
    p->tipo = (uint8_t)(b[i + 2] & 0x7F);
    if ((b[i + 2] & AIC_USB_CFG) != AIC_USB_CFG) {
        uint32_t ocupa = len + AIC_RX_HWHDR;
        if (i + ocupa > n) return -1;
        p->tipo = AIC_USB_DADOS;
        p->n = ocupa;
        *pos = i + ((ocupa + 3) & ~3u);
        return 1;
    }
    uint32_t ocupa = ((len + 3) & ~3u) + 4;
    if (i + len + 4 > n) return -1;
    p->n = len + 4;
    if (p->tipo == AIC_USB_CFG_RESP && len >= AIC_CAB_MSG + 4) {
        const uint8_t *m = b + i + 4;
        p->id = aic_l16(m);
        p->origem = aic_l16(m + 4);
        p->npar = aic_l16(m + 6);
        if ((uint32_t)p->npar > len - AIC_CAB_MSG - 4) p->npar = (uint16_t)(len - AIC_CAB_MSG - 4);
        p->par = m + 12;
    }
    *pos = i + ocupa > n ? n : i + ocupa;
    return 1;
}

/* ---------------------------------------------------------- tabla de parches (BT) */

#define AIC_PT_INF    0
#define AIC_PT_TRAP   1
#define AIC_PT_B4     2
#define AIC_PT_BTMODE 3
#define AIC_PT_PWRON  4
#define AIC_PT_AF     5
#define AIC_PT_VER    6
#define AIC_PT_MAX    16
#define AIC_EXT_MAX   4

typedef struct {
    char     nome[17];
    uint32_t tipo, pares;     /* pares (dirección, valor) */
    uint32_t desloc;          /* dónde empiezan los pares en el fichero */
} aic_pt_secao_t;

typedef struct {
    int      nsec;
    aic_pt_secao_t sec[AIC_PT_MAX];
    /* lo de la sección INF (aicbt_patch_info_t) */
    bool     tem_inf;
    uint32_t inf_pares;       /* pares de la INF que se escriben (como mucho 4) */
    uint32_t addr_adid, addr_patch;
    uint32_t n_ext;
    uint32_t ext_id[AIC_EXT_MAX], ext_addr[AIC_EXT_MAX];
    char     versao[64];      /* texto de AICBT_VER_INFO */
} aic_pt_t;

/* Lee fw_patch_table_*.bin: «AICBT_PT_TAG» (16 bytes) y secciones de [nombre 16][tipo u32]
 * [pares u32][pares*8 bytes]. Una sección de tipo >= 1000 o sin pares no lleva datos.
 * 0 bien, -1 no es una tabla o está cortada. */
static inline int aic_pt_ler(const uint8_t *d, uint32_t n, aic_pt_t *t)
{
    memset(t, 0, sizeof *t);
    if (n < 16 || memcmp(d, "AICBT_PT_TAG", 12) != 0) return -1;
    uint32_t p = 16;
    while (p < n) {
        if (p + 24 > n || t->nsec >= AIC_PT_MAX) return -1;
        aic_pt_secao_t *s = &t->sec[t->nsec++];
        memcpy(s->nome, d + p, 16); s->nome[16] = 0;
        s->tipo = aic_l32(d + p + 16);
        s->pares = aic_l32(d + p + 20);
        p += 24;
        if (s->tipo >= 1000 || s->pares == 0) { s->pares = 0; s->desloc = p; continue; }
        if (s->pares > (n - p) / 8) return -1;
        s->desloc = p;
        p += s->pares * 8;
    }
    /* La INF: (adid_addrinf, addr_adid) (patch_addrinf, addr_patch) (reset_addr, reset_val)
     * (adid_flag_addr, adid_flag) y, si hay más, (ext_patch_nb_addr, ext_patch_nb) seguido
     * de ext_patch_nb pares (id, dirección) de los fw_patch_*_ext<id>.bin. */
    for (int k = 0; k < t->nsec; k++) {
        aic_pt_secao_t *s = &t->sec[k];
        const uint8_t *v = d + s->desloc;
        if (s->tipo == AIC_PT_INF && !t->tem_inf) {
            if (s->pares == 0) continue;
            t->tem_inf = true;
            t->inf_pares = s->pares > 4 ? 4 : s->pares;
            if (s->pares >= 1) t->addr_adid = aic_l32(v + 4);
            if (s->pares >= 2) t->addr_patch = aic_l32(v + 12);
            if (s->pares > 4) {
                uint32_t next = aic_l32(v + 36);
                if (next > AIC_EXT_MAX || 5 + next > s->pares) return -1;
                t->n_ext = next;
                for (uint32_t e = 0; e < next; e++) {
                    t->ext_id[e] = aic_l32(v + 40 + 8 * e);
                    t->ext_addr[e] = aic_l32(v + 44 + 8 * e);
                }
            }
        } else if (s->tipo == AIC_PT_VER && s->pares) {
            uint32_t m = s->pares * 8 < sizeof t->versao - 1 ? s->pares * 8 : (uint32_t)sizeof t->versao - 1;
            uint32_t j = 0;
            for (; j < m && v[j]; j++) t->versao[j] = (char)(v[j] >= 32 && v[j] < 127 ? v[j] : '?');
            t->versao[j] = 0;
        }
    }
    return t->tem_inf ? 0 : -1;
}

/* Los valores que el driver de Linux pone en la sección BTMODE (aicbt_patch_table_load, con
 * los de aicbt_info[PRODUCT_ID_AIC8800D80]): el valor del par k (índice 2k+1 de los u32). */
static inline bool aic_pt_btmode_valor(uint32_t par, uint32_t *v)
{
    static const uint32_t val[9] = {
        1,            /* hwinfo < 0 (sin información del fabricante en la eFuse) */
        0xFFFFFFFFu,  /* hwinfo = -1 */
        0,            /* cpmode: trabajo */
        5,            /* btmode: AICBT_BTMODE_BT_ONLY_COANT */
        1,            /* btport: AICBT_BTPORT_MB (por USB, no por UART) */
        1500000,      /* uart_baud (no se usa con MB) */
        1,            /* uart_flowctrl */
        0,            /* lpm_enable */
        0x00006F2F,   /* txpwr_lvl del 8800D80 */
    };
    if (par >= 9) return false;
    *v = val[par];
    return true;
}

/* ---------------------------------------------------------- el chip (ROM) */

#define AIC_REV_U01  0x01
#define AIC_REV_U02  0x03
#define AIC_REV_U03  0x07
#define AIC_ID_H(c)  (((c) & 0xC0) == 0xC0)

#define AIC_REG_CHIP            0x40500000u   /* bits 16-23: revisión; bit 25 a 0: «MCU» (M80 con flash) */
#define AIC_RAM_FMAC_U02        0x120000u     /* donde va fmacfw_8800d80(_h)_u02.bin y desde donde arranca */
#define AIC_ADID_U02            0x00201940u   /* por omisión (la tabla de parches manda) */
#define AIC_PATCH_U02           0x0020B43Cu
#define AIC_PATCH_MAGIC         0x48435450u   /* «PTCH» */
#define AIC_PATCH_MAGIC2        0x50544348u   /* «HCTP» */
#define AIC_START_APP_AUTO      1
#define AIC_START_APP_REBOOT    3

/* La estructura aic_patch_t del firmware (desplazamientos). */
#define AIC_PS_MAGIC     0
#define AIC_PS_PAIR_START 4
#define AIC_PS_MAGIC2    8
#define AIC_PS_PAIR_CNT  12
#define AIC_PS_BLK_SIZE  (16 + 32)   /* block_size[4], tras block_dst[4] y block_src[4] */

static inline const char *aic_nome_rev(uint8_t c)
{
    switch (c & 0x3F) {
    case AIC_REV_U01: return "U01";
    case AIC_REV_U02: return "U02";
    case AIC_REV_U03: return "U03";
    case 0x0F: return "U04";
    case 0x1F: return "U05";
    }
    return "?";
}

/* ---------------------------------------------------------- transporte y carga */

/* Transporte: lo pone quien llama (kernel: usb_bulk; anfitrión: usbfs o un chip simulado).
 *   enviar:  bulk de salida, <0 error;
 *   receber: bulk de entrada, espera como mucho «ms»; >0 bytes, 0 nada, <0 error;
 *   ler:     un fichero de firmware por su nombre (sin carpeta); 0 bien (*d lo suelta soltar);
 *   esperar: pausa en ms. */
typedef struct {
    void *ctx;
    int  (*enviar)(void *ctx, const uint8_t *b, uint32_t n);
    int  (*receber)(void *ctx, uint8_t *b, uint32_t max, uint32_t ms);
    int  (*ler)(void *ctx, const char *nome, uint8_t **d, uint32_t *n);
    void (*soltar)(void *ctx, uint8_t *d);
    void (*esperar)(void *ctx, uint32_t ms);
} aic_es_t;

typedef struct {
    aic_es_t es;
    uint8_t  tx[AIC_MSG_MAX + 16];
    uint8_t  rx[2048 + 64];
    /* lo que se va sabiendo (para el registro y «wifi») */
    uint32_t reg_chip;
    uint8_t  chip_id;
    bool     mcu, chip_h;
    uint32_t fw_versao;             /* palabra de versión del firmware FullMAC (RAM + 0x1C) */
    uint32_t escritas, blocos, bytes;
    uint32_t erros, sem_resposta;
    const char *passo;              /* el paso en curso (si falla, dónde) */
    const char *motivo;             /* el fallo, en texto */
    char     bt_versao[64];
} aic_t;

/* Manda un mensaje y espera su confirmación «cfm» (0 = no espera). Copia hasta «max» bytes
 * de sus parámetros en «out». Devuelve los bytes de parámetros o -1. Los paquetes que no
 * son la confirmación (otros mensajes, datos) se ignoran. Plazo: 2 s (RWNX_80211_CMD_TIMEOUT_MS). */
static inline int aic_pedido(aic_t *a, uint16_t id, uint16_t dest, const void *par, uint16_t npar, uint16_t cfm,
                             void *out, uint32_t max)
{
    uint32_t n = aic_msg_montar(a->tx, sizeof a->tx, id, dest, par, npar);
    if (!n) { a->motivo = "mensaje demasiado largo"; return -1; }
    if (a->es.enviar(a->es.ctx, a->tx, n) < 0) { a->erros++; a->motivo = "error USB al mandar"; return -1; }
    if (!cfm) return 0;
    for (int intento = 0; intento < 8; intento++) {
        int r = a->es.receber(a->es.ctx, a->rx, 2048, 250);
        if (r < 0) { a->erros++; a->motivo = "error USB al recibir"; return -1; }
        if (r == 0) continue;
        uint32_t pos = 0;
        aic_pacote_t p;
        while (aic_rx_proximo(a->rx, (uint32_t)r, &pos, &p) == 1) {
            if (p.tipo != AIC_USB_CFG_RESP || p.id != cfm) continue;
            uint32_t k = p.npar < max ? p.npar : max;
            if (k && out) memcpy(out, p.par, k);
            return p.npar;
        }
    }
    a->sem_resposta++;
    a->motivo = "el chip no contesta (2 s sin confirmación)";
    return -1;
}

static inline int aic_ler_mem(aic_t *a, uint32_t addr, uint32_t *v)
{
    uint8_t par[4], cfm[8];
    aic_p32(par, addr);
    int r = aic_pedido(a, AIC_DBG_MEM_READ_REQ, AIC_TASK_DBG, par, 4, AIC_DBG_MEM_READ_CFM, cfm, 8);
    if (r < 8) { if (r >= 0) a->motivo = "respuesta corta a DBG_MEM_READ"; return -1; }
    if (aic_l32(cfm) != addr) { a->motivo = "DBG_MEM_READ contestó otra dirección"; return -1; }
    *v = aic_l32(cfm + 4);
    return 0;
}

static inline int aic_escrever_mem(aic_t *a, uint32_t addr, uint32_t v)
{
    uint8_t par[8], cfm[8];
    aic_p32(par, addr);
    aic_p32(par + 4, v);
    a->escritas++;
    return aic_pedido(a, AIC_DBG_MEM_WRITE_REQ, AIC_TASK_DBG, par, 8, AIC_DBG_MEM_WRITE_CFM, cfm, 8) < 0 ? -1 : 0;
}

/* Un bloque (<= 1 KB). Como en Linux, el parámetro va siempre entero (8 + 1024 bytes). */
static inline int aic_escrever_bloco(aic_t *a, uint32_t addr, const uint8_t *d, uint32_t n)
{
    static uint8_t par[8 + AIC_BLOCO];
    uint8_t cfm[4];
    if (n > AIC_BLOCO) return -1;
    memset(par, 0, sizeof par);
    aic_p32(par, addr);
    aic_p32(par + 4, n);
    memcpy(par + 8, d, n);
    a->blocos++;
    a->bytes += n;
    int r = aic_pedido(a, AIC_DBG_MEM_BLOCK_WRITE_REQ, AIC_TASK_DBG, par, (uint16_t)sizeof par, AIC_DBG_MEM_BLOCK_WRITE_CFM, cfm, 4);
    if (r < 0) return -1;
    if (r >= 4 && aic_l32(cfm) != 0) { a->motivo = "DBG_MEM_BLOCK_WRITE con estado de error"; return -1; }
    return 0;
}

/* Sube un fichero a la RAM del chip en bloques de 1 KB (rwnx_plat_bin_fw_upload_android). */
static inline int aic_subir(aic_t *a, uint32_t addr, const char *nome)
{
    uint8_t *d;
    uint32_t n;
    a->passo = nome;
    if (a->es.ler(a->es.ctx, nome, &d, &n) < 0 || n == 0) { a->motivo = "falta el fichero de firmware"; return -1; }
    AIC_LOG("[WIFI] AIC8800: %s (%u bytes) -> %x\n", nome, (unsigned)n, (unsigned)addr);
    int r = 0;
    for (uint32_t i = 0; i < n && r == 0; i += AIC_BLOCO)
        r = aic_escrever_bloco(a, addr + i, d + i, n - i > AIC_BLOCO ? AIC_BLOCO : n - i);
    a->es.soltar(a->es.ctx, d);
    return r;
}

/* Escribe los pares de la tabla de parches (aicbt_patch_table_load): la INF solo sus 4
 * primeros pares, la BTMODE con los valores del driver, la VER no se escribe, y tras la
 * POWER_ON 100 ms de espera. */
static inline int aic_pt_escrever(aic_t *a, const uint8_t *d, const aic_pt_t *t)
{
    for (int k = 0; k < t->nsec; k++) {
        const aic_pt_secao_t *s = &t->sec[k];
        if (s->tipo == AIC_PT_VER || s->tipo >= 1000) continue;
        uint32_t np = s->tipo == AIC_PT_INF ? (s->pares > 4 ? 4 : s->pares) : s->pares;
        for (uint32_t i = 0; i < np; i++) {
            uint32_t addr = aic_l32(d + s->desloc + 8 * i), v = aic_l32(d + s->desloc + 8 * i + 4);
            if (s->tipo == AIC_PT_BTMODE) aic_pt_btmode_valor(i, &v);
            if (aic_escrever_mem(a, addr, v) < 0) return -1;
        }
        if (s->tipo == AIC_PT_PWRON) a->es.esperar(a->es.ctx, 100);
    }
    return 0;
}

/* aicwf_patch_config_8800d80: dice al firmware FullMAC dónde están sus ajustes. */
static inline int aic_patch_config(aic_t *a)
{
    /* La tabla de ajustes (patch_tbl_d80 sin 5 GHz ni WoWLAN ni límite de potencia):
     * desplazamiento sobre config_base y valor. */
    static const uint32_t tbl[3][2] = {
        { 0x00B4, 0xF3010000 },   /* 2,4 GHz solo */
        { 0x0170, 0x0001000A },   /* contador de agregación de RX */
        { 0x0188, 0x00000001 },   /* user_ext_flags: USER_PWROFST_COVER_CALIB_FLAG */
    };
    uint32_t rd = AIC_RAM_FMAC_U02 + 0x0198, config_base, str_base, start = 0x001D7000;
    a->passo = "ajustes del firmware";
    if (aic_ler_mem(a, rd, &config_base) < 0) return -1;
    if (aic_ler_mem(a, rd + 8, &str_base) < 0) return -1;
    if (aic_ler_mem(a, AIC_RAM_FMAC_U02 + 0x01C, &a->fw_versao) < 0) return -1;
    if (a->fw_versao > 0x06090100) {
        uint32_t buf;
        if (aic_ler_mem(a, rd + 12, &buf) < 0) return -1;
        start = buf;
    }
    uint32_t n = sizeof tbl / sizeof tbl[0];
    if (aic_escrever_mem(a, str_base + AIC_PS_MAGIC, AIC_PATCH_MAGIC) < 0) return -1;
    if (aic_escrever_mem(a, str_base + AIC_PS_MAGIC2, AIC_PATCH_MAGIC2) < 0) return -1;
    if (aic_escrever_mem(a, str_base + AIC_PS_PAIR_START, start) < 0) return -1;
    if (aic_escrever_mem(a, str_base + AIC_PS_PAIR_CNT, n) < 0) return -1;
    for (uint32_t i = 0; i < n; i++) {
        if (aic_escrever_mem(a, start + 8 * i, tbl[i][0] + config_base) < 0) return -1;
        if (aic_escrever_mem(a, start + 8 * i + 4, tbl[i][1]) < 0) return -1;
    }
    for (int b = 0; b < 4; b++)
        if (aic_escrever_mem(a, str_base + AIC_PS_BLK_SIZE + 4u * (uint32_t)b, 0) < 0) return -1;
    return 0;
}

/* Lee la revisión del chip (system_config_8800d80). */
static inline int aic_ler_chip(aic_t *a)
{
    a->passo = "lectura del chip";
    if (aic_ler_mem(a, AIC_REG_CHIP, &a->reg_chip) < 0) return -1;
    a->chip_id = (uint8_t)(a->reg_chip >> 16);
    a->mcu = ((a->reg_chip >> 25) & 1) == 0;
    a->chip_h = AIC_ID_H(a->chip_id);
    return 0;
}

/* La carga entera desde la ROM (a69c:8d80) hasta «arrancar» el firmware FullMAC. Al
 * terminar bien, el chip se desconecta y vuelve como a69c:8d81 (o 8d83). 0 bien; -1 con
 * a->passo y a->motivo. Nombres de fichero de aic_compat_8800d80.h (revisiones U02/U03). */
static inline int aic_carregar(aic_t *a)
{
    static aic_pt_t t;
    a->motivo = "";
    if (aic_ler_chip(a) < 0) return -1;
    AIC_LOG("[WIFI] AIC8800: registro del chip %08x: revisión %s (%02x)%s%s\n", (unsigned)a->reg_chip, aic_nome_rev(a->chip_id),
            a->chip_id, a->chip_h ? ", variante H" : "", a->mcu ? ", con MCU (M80)" : "");
    if (a->chip_id != AIC_REV_U02 && a->chip_id != AIC_REV_U03 && (a->chip_id & 0x3F) != AIC_REV_U02 &&
        (a->chip_id & 0x3F) != AIC_REV_U03) {
        a->passo = "lectura del chip";
        a->motivo = "revisión del chip sin soporte (solo U02/U03)";
        return -1;
    }
    /* 1. la tabla de parches del Bluetooth (dice dónde van el ADID y el parche) */
    uint8_t *pt;
    uint32_t npt;
    a->passo = "fw_patch_table_8800d80_u02.bin";
    if (a->es.ler(a->es.ctx, "fw_patch_table_8800d80_u02.bin", &pt, &npt) < 0) { a->motivo = "falta el fichero de firmware"; return -1; }
    if (aic_pt_ler(pt, npt, &t) < 0) { a->es.soltar(a->es.ctx, pt); a->motivo = "tabla de parches no válida"; return -1; }
    memcpy(a->bt_versao, t.versao, sizeof a->bt_versao);
    uint32_t adid = t.addr_adid ? t.addr_adid : AIC_ADID_U02, patch = t.addr_patch ? t.addr_patch : AIC_PATCH_U02;
    AIC_LOG("[WIFI] AIC8800: tabla de parches: %d secciones, ADID %x, parche %x, %u extra; versión «%s»\n", t.nsec,
            (unsigned)adid, (unsigned)patch, (unsigned)t.n_ext, t.versao);
    int r = aic_subir(a, adid, "fw_adid_8800d80_u02.bin");
    if (r == 0) r = aic_subir(a, patch, "fw_patch_8800d80_u02.bin");
    for (uint32_t e = 0; r == 0 && e < t.n_ext; e++) {
        static char nome[48];
        if (t.ext_id[e] > 9) { a->motivo = "parche extra con número raro"; r = -1; break; }
        memcpy(nome, "fw_patch_8800d80_u02_ext0.bin", 30);
        nome[24] = (char)('0' + t.ext_id[e]);
        r = aic_subir(a, t.ext_addr[e], nome);
    }
    if (r == 0) { a->passo = "tabla de parches"; r = aic_pt_escrever(a, pt, &t); }
    a->es.soltar(a->es.ctx, pt);
    if (r < 0) return -1;
    /* 2. el firmware FullMAC, sus ajustes y arrancarlo */
    if (aic_subir(a, AIC_RAM_FMAC_U02, a->chip_h ? "fmacfw_8800d80_h_u02.bin" : "fmacfw_8800d80_u02.bin") < 0) return -1;
    if (aic_patch_config(a) < 0) return -1;
    AIC_LOG("[WIFI] AIC8800: firmware FullMAC versión %08x; %u escrituras, %u bloques (%u KB); se arranca\n",
            (unsigned)a->fw_versao, (unsigned)a->escritas, (unsigned)a->blocos, (unsigned)(a->bytes / 1024));
    a->passo = "arranque";
    uint8_t par[8];
    aic_p32(par, AIC_RAM_FMAC_U02);
    aic_p32(par + 4, AIC_START_APP_AUTO);
    if (aic_pedido(a, AIC_DBG_START_APP_REQ, AIC_TASK_DBG, par, 8, 0, (void *)0, 0) < 0) return -1;
    a->passo = "hecho";
    return 0;
}


/* D515: manda al chip de vuelta a la ROM (DBG_START_APP de tipo REBOOT, como rwnx_send_reboot de aic_load_fw
 * cuando se encuentra un 8d81 que no cargó él: reinicio en caliente desde otro sistema). El pincho se desconecta
 * y vuelve como a69c:8d80. 0 = la orden salió. */
static inline int aic_reiniciar(aic_t *a)
{
    uint8_t par[8];
    aic_p32(par, 2000);                   /* retardo en ms, como rwnx_send_reboot */
    aic_p32(par + 4, AIC_START_APP_REBOOT);
    uint32_t n = aic_msg_montar(a->tx, sizeof a->tx, AIC_DBG_START_APP_REQ, AIC_TASK_DBG, par, 8);
    if (!n) return -1;
    if (a->es.enviar(a->es.ctx, a->tx, n) < 0) { a->erros++; return -1; }
    return 0;
}

/* ---------------------------------------------------------- FullMAC (a69c:8d81)
 * Después de la carga, el firmware hace la MLME (búsqueda, autenticación, asociación) y
 * el sistema le habla por mensajes LMAC/UMAC (lmac_msg.h de rwnx_fmac). Los formatos de
 * los mensajes se midieron con offsetof sobre las cabeceras del driver de Linux para un
 * ARM/x86 de 32 o 64 bits (alineación natural, sin «packed»). */

#define AIC_MM_RESET_REQ            AIC_MSG(AIC_TASK_MM, 0x00)
#define AIC_MM_RESET_CFM            AIC_MSG(AIC_TASK_MM, 0x01)
#define AIC_MM_START_REQ            AIC_MSG(AIC_TASK_MM, 0x02)
#define AIC_MM_START_CFM            AIC_MSG(AIC_TASK_MM, 0x03)
#define AIC_MM_VERSION_REQ          AIC_MSG(AIC_TASK_MM, 0x04)
#define AIC_MM_VERSION_CFM          AIC_MSG(AIC_TASK_MM, 0x05)
#define AIC_MM_ADD_IF_REQ           AIC_MSG(AIC_TASK_MM, 0x06)
#define AIC_MM_ADD_IF_CFM           AIC_MSG(AIC_TASK_MM, 0x07)
#define AIC_MM_KEY_ADD_REQ          AIC_MSG(AIC_TASK_MM, 0x24)
#define AIC_MM_KEY_ADD_CFM          AIC_MSG(AIC_TASK_MM, 0x25)
#define AIC_MM_KEY_DEL_REQ          AIC_MSG(AIC_TASK_MM, 0x26)
#define AIC_MM_KEY_DEL_CFM          AIC_MSG(AIC_TASK_MM, 0x27)
#define AIC_MM_SET_RF_CALIB_REQ     AIC_MSG(AIC_TASK_MM, 0x69)
#define AIC_MM_SET_RF_CALIB_CFM     AIC_MSG(AIC_TASK_MM, 0x6A)
#define AIC_MM_GET_MAC_ADDR_REQ     AIC_MSG(AIC_TASK_MM, 0x73)
#define AIC_MM_GET_MAC_ADDR_CFM     AIC_MSG(AIC_TASK_MM, 0x74)
#define AIC_MM_SET_TXPWR_IDX_LVL_REQ AIC_MSG(AIC_TASK_MM, 0x77)
#define AIC_MM_SET_TXPWR_IDX_LVL_CFM AIC_MSG(AIC_TASK_MM, 0x78)
#define AIC_MM_SET_STACK_START_REQ  AIC_MSG(AIC_TASK_MM, 0x7B)
#define AIC_MM_SET_STACK_START_CFM  AIC_MSG(AIC_TASK_MM, 0x7C)
/* D515: aviso de la tarea MM sin petición, cada pocos segundos (12 bytes); no hace falta atenderlo */
#define AIC_MM_AVISO_PERIODICO      AIC_MSG(AIC_TASK_MM, 0x4F)
#define AIC_MM_GET_FW_VERSION_REQ   AIC_MSG(AIC_TASK_MM, 0x80)
#define AIC_MM_GET_FW_VERSION_CFM   AIC_MSG(AIC_TASK_MM, 0x81)
#define AIC_MM_FW_PANIC_IND_TASK    AIC_TASK_MM
#define AIC_SCANU_START_REQ         AIC_MSG(AIC_TASK_SCANU, 0)
#define AIC_SCANU_START_CFM         AIC_MSG(AIC_TASK_SCANU, 1)
#define AIC_SCANU_RESULT_IND        AIC_MSG(AIC_TASK_SCANU, 4)
#define AIC_SCANU_START_CFM_ADD     AIC_MSG(AIC_TASK_SCANU, 9)    /* SCANU_START_CFM_ADDTIONAL: la orden se aceptó */
#define AIC_ME_CONFIG_REQ           AIC_MSG(AIC_TASK_ME, 0)
#define AIC_ME_CONFIG_CFM           AIC_MSG(AIC_TASK_ME, 1)
#define AIC_ME_CHAN_CONFIG_REQ      AIC_MSG(AIC_TASK_ME, 2)
#define AIC_ME_CHAN_CONFIG_CFM      AIC_MSG(AIC_TASK_ME, 3)
#define AIC_ME_SET_CONTROL_PORT_REQ AIC_MSG(AIC_TASK_ME, 4)
#define AIC_ME_SET_CONTROL_PORT_CFM AIC_MSG(AIC_TASK_ME, 5)
#define AIC_ME_TKIP_MIC_FAILURE_IND AIC_MSG(AIC_TASK_ME, 6)
#define AIC_ME_TX_CREDITS_UPDATE_IND AIC_MSG(AIC_TASK_ME, 11)
#define AIC_SM_CONNECT_REQ          AIC_MSG(AIC_TASK_SM, 0)
#define AIC_SM_CONNECT_CFM          AIC_MSG(AIC_TASK_SM, 1)
#define AIC_SM_CONNECT_IND          AIC_MSG(AIC_TASK_SM, 2)
#define AIC_SM_DISCONNECT_REQ       AIC_MSG(AIC_TASK_SM, 3)
#define AIC_SM_DISCONNECT_CFM       AIC_MSG(AIC_TASK_SM, 4)
#define AIC_SM_DISCONNECT_IND       AIC_MSG(AIC_TASK_SM, 5)
#define AIC_SM_EXTERNAL_AUTH_IND    AIC_MSG(AIC_TASK_SM, 6)

/* Tamaños de los parámetros (sizeof en el driver de Linux). */
#define AIC_SZ_ME_CONFIG       112
#define AIC_SZ_ME_CHAN_CONFIG  254
#define AIC_SZ_MM_START        72
#define AIC_SZ_MM_ADD_IF       10
#define AIC_SZ_SCANU_START     376
#define AIC_SZ_SM_CONNECT      320
#define AIC_SZ_SM_DISCONNECT   4
#define AIC_SZ_MM_KEY_ADD      44
#define AIC_SZ_MM_RF_CALIB     24
#define AIC_SZ_TXPWR_LVL       95

/* sm_connect_req.flags */
#define AIC_CONTROL_PORT_HOST  (1u << 0)
#define AIC_CONTROL_PORT_NO_ENC (1u << 1)
#define AIC_DISABLE_HT         (1u << 2)
#define AIC_WPA_WPA2_IN_USE    (1u << 3)
#define AIC_MFP_IN_USE         (1u << 4)

/* Cifrados de mm_key_add_req (MAC_CIPHER_*). */
#define AIC_CIFRA_WEP40   0
#define AIC_CIFRA_TKIP    1
#define AIC_CIFRA_CCMP    2
#define AIC_CIFRA_WEP104  3

/* La cabecera de recepción de una trama de datos (struct hw_rxhdr, 56 bytes + 4 de relleno). */
#define AIC_RX_DECR(h)      (((h)[36] >> 2) & 7)    /* 0 sin cifrar, 1 WEP, 2 TKIP, 3 CCMP... */
#define AIC_RX_E_80211(h)   (((h)[48] >> 1) & 1)    /* flags_is_80211_mpdu */
#define AIC_RX_SUBIR(h)     (((h)[48] >> 6) & 1)    /* flags_upload */
#define AIC_RX_VIF(h)       ((h)[49])
#define AIC_RX_STA(h)       ((h)[50])
#define AIC_RX_RSSI(h)      ((int8_t)(h)[14])       /* rssi_leg (dBm) */
#define AIC_RX_FREQ(h)      aic_l16((h) + 42)       /* phy_prim20_freq */
#define AIC_DESC_TX         28                       /* struct hostdesc (FullMAC, sin MU-MIMO) */

typedef struct {
    uint8_t  mac[6];
    char     fw[64];              /* MM_GET_FW_VERSION */
    uint32_t versao_lmac;         /* MM_VERSION */
    uint32_t versao_phy, versao_machw, recursos;
    uint8_t  max_sta, max_vif;
    bool     tem_5g;
    uint8_t  vendor_info;
    uint8_t  vif;                 /* índice de la interfaz de estación (MM_ADD_IF) */
    uint32_t calib[4];            /* MM_SET_RF_CALIB_CFM */
} aic_fmac_t;

/* Las tasas del pincho por omisión (aic_userconfig_8800d80.txt de Aicsemi: 18 dBm las
 * bajas, menos las altas). Mismo formato que txpwr_lvl_conf_v3_t (95 bytes). */
static inline void aic_txpwr_v3(uint8_t *p)
{
    static const int8_t b[12] = { 18, 18, 18, 18, 18, 18, 18, 18, 16, 16, 15, 15 };
    static const int8_t n[10] = { 18, 18, 18, 18, 16, 16, 15, 15, 14, 14 };
    static const int8_t ax[12] = { 18, 18, 18, 18, 16, 16, 15, 15, 14, 14, 13, 13 };
    static const int8_t a5[12] = { -128, -128, -128, -128, 18, 18, 18, 18, 16, 16, 15, 15 };
    static const int8_t n5[10] = { 18, 18, 18, 18, 16, 16, 15, 15, 14, 14 };
    static const int8_t ax5[12] = { 18, 18, 18, 18, 16, 16, 14, 14, 13, 13, 12, 12 };
    memset(p, 0, AIC_SZ_TXPWR_LVL);
    p[0] = 1;
    memcpy(p + 1, b, 12); memcpy(p + 13, n, 10); memcpy(p + 23, ax, 12);
    memcpy(p + 35, a5, 12); memcpy(p + 47, n5, 10); memcpy(p + 57, ax5, 12);
}

/* Las indicaciones que llegan mientras se espera algo: el kernel las mira (conexión,
 * desconexión, resultados de búsqueda, pánico del firmware). La pone quien llama. */
typedef void (*aic_ind_t)(void *ctx, const aic_pacote_t *p);

/* aic_pedido, pero dando a «ind» los mensajes que no son la confirmación. */
static inline int aic_pedido_ind(aic_t *a, uint16_t id, uint16_t dest, const void *par, uint16_t npar, uint16_t cfm,
                                 void *out, uint32_t max, aic_ind_t ind, void *ctx, uint32_t plazo_ms)
{
    uint32_t n = aic_msg_montar(a->tx, sizeof a->tx, id, dest, par, npar);
    if (!n) { a->motivo = "mensaje demasiado largo"; return -1; }
    if (a->es.enviar(a->es.ctx, a->tx, n) < 0) { a->erros++; a->motivo = "error USB al mandar"; return -1; }
    if (!cfm) return 0;
    for (uint32_t t = 0; t < plazo_ms; t += 100) {
        int r = a->es.receber(a->es.ctx, a->rx, 2048, 100);
        if (r < 0) { a->erros++; a->motivo = "error USB al recibir"; return -1; }
        uint32_t pos = 0;
        aic_pacote_t p;
        int achou = -2;
        while (r > 0 && aic_rx_proximo(a->rx, (uint32_t)r, &pos, &p) == 1) {
            if (p.tipo == AIC_USB_CFG_RESP && p.id == cfm && achou == -2) {
                uint32_t k = p.npar < max ? p.npar : max;
                if (k && out) memcpy(out, p.par, k);
                achou = p.npar;
            } else if (ind) ind(ctx, &p);
        }
        if (achou != -2) return achou;
    }
    a->sem_resposta++;
    a->motivo = "el firmware no contesta";
    return -1;
}

#define AIC_PED(a, id, dest, par, n, cfm, out, max) aic_pedido_ind(a, id, dest, par, n, cfm, out, max, (aic_ind_t)0, (void *)0, 2000)

/* El arranque FullMAC (rwnx_cfg80211_init + rwnx_open de aic8800_fdrv para el 8800D81):
 * pila en marcha, versión, potencia y calibración del radio, MAC de la eFuse, reinicio de
 * la MAC, configuración (HT a 20 MHz, sin VHT/HE ni ahorro de energía), canales 1-13,
 * arranque y una interfaz de estación. 0 bien; -1 con a->passo y a->motivo. */
static inline int aic_fmac_iniciar(aic_t *a, aic_fmac_t *f)
{
    uint8_t par[AIC_SZ_ME_CHAN_CONFIG], cfm[64];
    memset(f, 0, sizeof *f);
    a->motivo = "";
    a->passo = "MM_SET_STACK_START";
    memset(par, 0, 4);
    par[0] = 1;           /* is_stack_start */
    par[2] = 0x20;        /* set_vendor_info = CO_BIT(5) (8800D81 con 5 GHz en el driver) */
    if (AIC_PED(a, AIC_MM_SET_STACK_START_REQ, AIC_TASK_MM, par, 4, AIC_MM_SET_STACK_START_CFM, cfm, 2) < 0) return -1;
    f->tem_5g = cfm[0] != 0;
    f->vendor_info = cfm[1];
    a->passo = "MM_GET_FW_VERSION";
    par[0] = 0;
    memset(cfm, 0, sizeof cfm);
    if (AIC_PED(a, AIC_MM_GET_FW_VERSION_REQ, AIC_TASK_MM, par, 1, AIC_MM_GET_FW_VERSION_CFM, cfm, 64) < 0) return -1;
    uint32_t nv = cfm[0] > 63 ? 63 : cfm[0];
    for (uint32_t i = 0; i < nv; i++) f->fw[i] = (char)(cfm[1 + i] >= 32 && cfm[1 + i] < 127 ? cfm[1 + i] : '?');
    f->fw[nv] = 0;
    /* aicwf_set_rf_config_8800d80: potencia (v3); el ajuste por canal y el desfase están
     * apagados en la configuración por omisión, así que no se mandan; calibración. */
    a->passo = "MM_SET_TXPWR_IDX_LVL";
    aic_txpwr_v3(par);
    if (AIC_PED(a, AIC_MM_SET_TXPWR_IDX_LVL_REQ, AIC_TASK_MM, par, AIC_SZ_TXPWR_LVL, AIC_MM_SET_TXPWR_IDX_LVL_CFM, cfm, 4) < 0) return -1;
    a->passo = "MM_SET_RF_CALIB";
    memset(par, 0, AIC_SZ_MM_RF_CALIB);
    aic_p32(par, 0x0F8F);          /* cal_cfg_24g */
    aic_p32(par + 4, 0x0F0F);      /* cal_cfg_5g */
    aic_p32(par + 8, 0x0C34C008);  /* param_alpha */
    aic_p32(par + 12, 0);          /* bt_calib_en */
    aic_p32(par + 16, 0x264203);   /* bt_calib_param */
    if (AIC_PED(a, AIC_MM_SET_RF_CALIB_REQ, AIC_TASK_MM, par, AIC_SZ_MM_RF_CALIB, AIC_MM_SET_RF_CALIB_CFM, cfm, 16) < 0) return -1;
    for (int i = 0; i < 4; i++) f->calib[i] = aic_l32(cfm + 4 * i);
    a->passo = "MM_GET_MAC_ADDR";
    aic_p32(par, 1);
    if (AIC_PED(a, AIC_MM_GET_MAC_ADDR_REQ, AIC_TASK_MM, par, 4, AIC_MM_GET_MAC_ADDR_CFM, cfm, 6) < 6) {
        if (!a->motivo[0]) a->motivo = "respuesta corta";
        return -1;
    }
    memcpy(f->mac, cfm, 6);
    a->passo = "MM_RESET";
    if (AIC_PED(a, AIC_MM_RESET_REQ, AIC_TASK_MM, par, 0, AIC_MM_RESET_CFM, cfm, 0) < 0) return -1;
    a->passo = "MM_VERSION";
    memset(cfm, 0, 28);
    if (AIC_PED(a, AIC_MM_VERSION_REQ, AIC_TASK_MM, par, 0, AIC_MM_VERSION_CFM, cfm, 28) < 0) return -1;
    f->versao_lmac = aic_l32(cfm);
    f->versao_machw = aic_l32(cfm + 4);
    f->versao_phy = aic_l32(cfm + 12);
    f->recursos = aic_l32(cfm + 20);
    f->max_sta = (uint8_t)aic_l16(cfm + 24);
    f->max_vif = cfm[26];
    /* ME_CONFIG_REQ: HT a 20 MHz (LDPC, GI corto, STBC de recepción de 1 flujo), MCS 0-7. */
    a->passo = "ME_CONFIG";
    memset(par, 0, AIC_SZ_ME_CONFIG);
    aic_p16(par + 0, 0x0001 | 0x0020 | 0x0100);  /* ht_capa_info */
    par[2] = 0x03 | (0x05 << 2);                 /* a_mpdu_param: 64 KB, densidad 4 us */
    par[3] = 0xFF;                               /* mcs_rate[0]: MCS 0-7 */
    aic_p16(par + 3 + 10, 65);                   /* rx_highest = 65 Mb/s */
    par[3 + 12] = 0x01;                          /* TX MCS set definido */
    aic_p16(par + 100, 1000);                    /* tx_lft (RWNX_TX_LIFETIME_MS) */
    par[102] = 0;                                /* phy_bw_max: 20 MHz */
    par[103] = 1;                                /* ht_supp */
    if (AIC_PED(a, AIC_ME_CONFIG_REQ, AIC_TASK_ME, par, AIC_SZ_ME_CONFIG, AIC_ME_CONFIG_CFM, cfm, 0) < 0) return -1;
    /* ME_CHAN_CONFIG_REQ: los canales 1-13 de 2,4 GHz (20 dBm como mucho), ninguno de 5 GHz. */
    a->passo = "ME_CHAN_CONFIG";
    memset(par, 0, AIC_SZ_ME_CHAN_CONFIG);
    for (int c = 0; c < 13; c++) {
        uint8_t *e = par + 6 * c;
        aic_p16(e, (uint16_t)(2412 + 5 * c));
        e[2] = 0;      /* banda 2,4 GHz */
        e[3] = 0;      /* flags */
        e[4] = 20;     /* tx_power */
    }
    par[252] = 13;
    par[253] = 0;
    if (AIC_PED(a, AIC_ME_CHAN_CONFIG_REQ, AIC_TASK_ME, par, AIC_SZ_ME_CHAN_CONFIG, AIC_ME_CHAN_CONFIG_CFM, cfm, 0) < 0) return -1;
    /* MM_START_REQ: phy_cfg a cero (como lo deja el driver), uapsd_timeout 300, reloj lento 20 ppm. */
    a->passo = "MM_START";
    memset(par, 0, AIC_SZ_MM_START);
    aic_p32(par + 64, 300);
    aic_p16(par + 68, 20);
    if (AIC_PED(a, AIC_MM_START_REQ, AIC_TASK_MM, par, AIC_SZ_MM_START, AIC_MM_START_CFM, cfm, 0) < 0) return -1;
    a->passo = "MM_ADD_IF";
    memset(par, 0, AIC_SZ_MM_ADD_IF);
    par[0] = 0;                    /* MM_STA */
    memcpy(par + 2, f->mac, 6);
    if (AIC_PED(a, AIC_MM_ADD_IF_REQ, AIC_TASK_MM, par, AIC_SZ_MM_ADD_IF, AIC_MM_ADD_IF_CFM, cfm, 2) < 2) {
        if (!a->motivo[0]) a->motivo = "respuesta corta";
        return -1;
    }
    if (cfm[0] != 0) { a->motivo = "MM_ADD_IF con estado de error"; return -1; }
    f->vif = cfm[1];
    a->passo = "listo";
    return 0;
}

/* Un resultado de búsqueda (SCANU_RESULT_IND): la trama de baliza o respuesta a sondeo
 * entera (802.11, sin FCS), su señal y su frecuencia. 0 si no es uno válido. */
typedef struct {
    const uint8_t *q;
    uint32_t n;
    int8_t   rssi;
    uint16_t freq;
} aic_resultado_t;

static inline bool aic_resultado(const aic_pacote_t *p, aic_resultado_t *r)
{
    if (p->tipo != AIC_USB_CFG_RESP || p->id != AIC_SCANU_RESULT_IND || p->npar < 12) return false;
    uint32_t n = aic_l16(p->par);
    if (n > (uint32_t)p->npar - 12u || n < 36) return false;
    r->q = p->par + 12;
    r->n = n;
    r->rssi = (int8_t)p->par[9];
    r->freq = aic_l16(p->par + 4);
    return true;
}

static inline int aic_canal_de(uint16_t f)
{
    if (f == 2484) return 14;
    if (f >= 2412 && f <= 2472) return (f - 2407) / 5;
    if (f >= 5000 && f <= 5900) return (f - 5000) / 5;
    return 0;
}

/* SCANU_START_REQ con los canales 1-13 y un SSID (vacío = el comodín, búsqueda de todas). */
static inline uint32_t aic_montar_busca(uint8_t *par, uint8_t vif, const uint8_t *ssid, uint8_t nssid)
{
    memset(par, 0, AIC_SZ_SCANU_START);
    for (int c = 0; c < 13; c++) {
        uint8_t *e = par + 6 * c;
        aic_p16(e, (uint16_t)(2412 + 5 * c));
        e[4] = 20;
    }
    if (nssid > 32) nssid = 32;
    par[252] = nssid;
    if (nssid) memcpy(par + 253, ssid, nssid);
    memset(par + 352, 0xFF, 6);    /* bssid: difusión */
    par[366] = vif;
    par[367] = 13;                 /* chan_cnt */
    par[368] = 1;                  /* ssid_cnt */
    return AIC_SZ_SCANU_START;
}

/* SM_CONNECT_REQ: el firmware se autentica (abierta) y se asocia; con WPA/WPA2 el saludo de
 * cuatro pasos lo hace el sistema (control de puerto en el anfitrión) y luego instala las
 * claves con MM_KEY_ADD_REQ. «ies» son los elementos que añade a la asociación (el RSN). */
static inline uint32_t aic_montar_conexao(uint8_t *par, uint8_t vif, const uint8_t *ssid, uint8_t nssid, const uint8_t bssid[6],
                                          uint16_t freq, bool wpa, const uint8_t *ies, uint16_t nies)
{
    memset(par, 0, AIC_SZ_SM_CONNECT);
    if (nssid > 32) nssid = 32;
    par[0] = nssid;
    memcpy(par + 1, ssid, nssid);
    memcpy(par + 34, bssid, 6);
    aic_p16(par + 40, freq);
    par[42] = 0;                   /* banda 2,4 GHz */
    /* Como cfg80211 con wpa_supplicant: el puerto controlado lo lleva el sistema solo con WPA/WPA2
     * (en una red abierta el firmware lo abre al asociarse). */
    uint32_t flags = wpa ? (AIC_CONTROL_PORT_HOST | AIC_WPA_WPA2_IN_USE) : 0;
    aic_p32(par + 48, flags);
    par[52] = 0x88; par[53] = 0x8E;   /* ctrl_port_ethertype (como lo da cfg80211: el EtherType en orden de red) */
    if (nies > 256) nies = 256;
    aic_p16(par + 54, nies);
    aic_p16(par + 56, 0);          /* listen_interval: el del firmware */
    par[58] = 0;                   /* dont_wait_bcmc = !listen_bcmc */
    par[59] = 0;                   /* WLAN_AUTH_OPEN */
    par[60] = 0;                   /* uapsd_queues */
    par[61] = vif;
    if (nies) memcpy(par + 64, ies, nies);
    return AIC_SZ_SM_CONNECT;
}

/* SM_CONNECT_IND: estado (0 = asociado), BSSID, índice de la estación del AP, AID. */
typedef struct {
    uint16_t estado;
    uint8_t  bssid[6];
    uint8_t  vif, ap_idx;
    bool     qos;
    uint16_t aid, freq;
} aic_conexao_t;

static inline bool aic_conexao(const aic_pacote_t *p, aic_conexao_t *c)
{
    if (p->tipo != AIC_USB_CFG_RESP || p->id != AIC_SM_CONNECT_IND || p->npar < 828) return false;
    const uint8_t *q = p->par;
    c->estado = aic_l16(q);
    memcpy(c->bssid, q + 2, 6);
    c->vif = q[9];
    c->ap_idx = q[10];
    c->qos = q[12] != 0;
    c->aid = aic_l16(q + 820);
    c->freq = aic_l16(q + 824);
    return true;
}

/* MM_KEY_ADD_REQ: clave de par (sta_idx = la del AP, pairwise) o de grupo (sta_idx 0xFF,
 * key_idx = el índice). La clave va en mac_sec_key {length, u32 array[8]} desde el byte 4. */
static inline uint32_t aic_montar_chave(uint8_t *par, uint8_t vif, uint8_t sta, uint8_t idx, const uint8_t *k, uint8_t nk,
                                        uint8_t cifra, bool de_par)
{
    memset(par, 0, AIC_SZ_MM_KEY_ADD);
    if (nk > 32) nk = 32;
    par[0] = idx;
    par[1] = de_par ? sta : 0xFF;
    par[4] = nk;
    memcpy(par + 8, k, nk);
    par[40] = cifra;
    par[41] = vif;
    par[42] = 0;
    par[43] = de_par ? 1 : 0;
    return AIC_SZ_MM_KEY_ADD;
}

/* Trama de datos hacia el firmware: [long total (12 bits)] [0x01] [0] + hostdesc (28) + el
 * cuerpo de la trama Ethernet sin sus 14 bytes de cabecera, redondeado a 4. Devuelve el
 * total o 0 si no cabe. */
static inline uint32_t aic_montar_dados(uint8_t *b, uint32_t max, const uint8_t *eth, uint32_t n, uint8_t vif, uint8_t sta,
                                        uint8_t tid)
{
    if (n < 14) return 0;
    uint32_t corpo = n - 14, total = AIC_CAB_USB + AIC_DESC_TX + corpo;
    uint32_t alinhado = (total + 3) & ~3u;
    if (alinhado > max || alinhado > 0xFFF) return 0;
    memset(b, 0, AIC_CAB_USB + AIC_DESC_TX);
    aic_p16(b, (uint16_t)(alinhado & 0x0FFF));
    b[2] = 0x01;
    uint8_t *d = b + AIC_CAB_USB;
    aic_p16(d + 0, (uint16_t)corpo);   /* packet_len */
    memcpy(d + 8, eth, 6);             /* eth_dest_addr */
    memcpy(d + 14, eth + 6, 6);        /* eth_src_addr */
    d[20] = eth[12]; d[21] = eth[13];  /* ethertype tal cual (orden de red) */
    d[22] = 1;                         /* ac: la cola de hardware de la TID 0 (RWNX_HWQ_BE) */
    d[23] = tid;
    d[24] = vif;
    d[25] = sta;
    memcpy(b + AIC_CAB_USB + AIC_DESC_TX, eth + 14, corpo);
    if (alinhado > total) memset(b + total, 0, alinhado - total);
    return alinhado;
}

/* Una trama de datos recibida (paquete de tipo datos): la cabecera hw_rxhdr y, detrás, la
 * MPDU 802.11 ya descifrada por el chip (con la cabecera del cifrado aún puesta). La
 * pasa a Ethernet: destino, origen (según To/From DS), EtherType del LLC/SNAP y la carga.
 * Devuelve los bytes de «eth» o 0 si no es una trama de datos que entregar. */
static inline uint32_t aic_rx_eth(const aic_pacote_t *p, uint8_t *eth, uint32_t max, int *rssi, bool *eapol)
{
    if (p->tipo != AIC_USB_DADOS || p->n < AIC_RX_HWHDR + 24) return 0;
    const uint8_t *hw = p->q;                     /* hw_rxhdr: empieza por hw_vect.len (la longitud del paquete) */
    uint32_t len = aic_l16(p->q);
    const uint8_t *m = p->q + AIC_RX_HWHDR;
    if (len > p->n - AIC_RX_HWHDR) len = p->n - AIC_RX_HWHDR;
    if (len < 24 + 8) return 0;
    if ((m[0] & 0x0C) != 0x08) return 0;          /* solo datos */
    if (m[0] & 0x40) return 0;                    /* sin carga (Null, QoS Null) */
    uint32_t hl = 24;
    if (m[0] & 0x80) {                            /* QoS */
        hl += 2;
        if (m[hl - 2] & 0x80) return 0;           /* A-MSDU: no (el firmware lo deshace casi siempre) */
    }
    if (m[1] & 0x80) hl += 4;                     /* HTC */
    if ((m[1] & 0x03) == 0x03) return 0;          /* 4 direcciones: no */
    switch (AIC_RX_DECR(hw)) {
    case 1: hl += 4; break;                       /* WEP */
    case 2: case 3: case 4: case 5: case 6: hl += 8; break;   /* TKIP, CCMP, GCMP */
    case 7: hl += 18; break;                      /* WAPI */
    default: break;
    }
    if (len < hl + 8) return 0;
    const uint8_t *llc = m + hl;
    if (!(llc[0] == 0xAA && llc[1] == 0xAA && llc[2] == 0x03)) return 0;
    uint32_t carga = len - hl - 8;
    if (14 + carga > max) return 0;
    const uint8_t *da, *sa;
    if ((m[1] & 0x03) == 0x02) { da = m + 4; sa = m + 16; }        /* From DS: lo normal en una estación */
    else if ((m[1] & 0x03) == 0x01) { da = m + 16; sa = m + 10; }  /* To DS */
    else { da = m + 4; sa = m + 10; }
    memcpy(eth, da, 6);
    memcpy(eth + 6, sa, 6);
    eth[12] = llc[6]; eth[13] = llc[7];
    memcpy(eth + 14, llc + 8, carga);
    if (rssi) *rssi = AIC_RX_RSSI(hw);
    if (eapol) *eapol = llc[6] == 0x88 && llc[7] == 0x8E;
    return 14 + carga;
}

#endif
