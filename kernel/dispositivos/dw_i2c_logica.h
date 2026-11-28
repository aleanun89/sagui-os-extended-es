// SPDX-License-Identifier: GPL-3.0-only
/* dw_i2c_logica.h - la parte pura del controlador I2C DesignWare (DW_apb_i2c) en modo maestro por
 * sondeo (D514): registros, cuentas de la señal de reloj y la máquina de estados de una transferencia
 * («escribir n bytes y, con un reinicio, leer m»). Sin acceso directo al hardware: el kernel
 * (i2c_hid.c) le da funciones para leer y escribir registros y para mirar el plazo; las pruebas del
 * PC (tests/i2c_hid_unidad.c) le dan un controlador simulado con sus colas.
 *
 * Fuentes (solo hechos: desplazamientos y bits de los registros, fórmulas de las cuentas; el código
 * es propio): el «DesignWare DW_apb_i2c Databook» (resumido en la documentación pública de los
 * fabricantes que lo integran), el driver dwiic(4) de OpenBSD (licencia ISC) y el de Linux
 * (drivers/i2c/busses/i2c-designware-*, GPL-2.0, solo para contrastar). Ver docs/terceros.md. */
#ifndef SAGUI_DW_I2C_LOGICA_H
#define SAGUI_DW_I2C_LOGICA_H
#ifdef SAGUI_KERNEL
#include "tipos.h"
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#endif

/* ------------------------------------------------------------ registros */

#define DW_IC_CON            0x00
#define DW_IC_TAR            0x04
#define DW_IC_DATA_CMD       0x10
#define DW_IC_SS_SCL_HCNT    0x14
#define DW_IC_SS_SCL_LCNT    0x18
#define DW_IC_FS_SCL_HCNT    0x1C
#define DW_IC_FS_SCL_LCNT    0x20
#define DW_IC_INTR_STAT      0x2C
#define DW_IC_INTR_MASK      0x30
#define DW_IC_RAW_INTR_STAT  0x34
#define DW_IC_RX_TL          0x38
#define DW_IC_TX_TL          0x3C
#define DW_IC_CLR_INTR       0x40
#define DW_IC_CLR_TX_ABRT    0x54
#define DW_IC_CLR_STOP_DET   0x60
#define DW_IC_ENABLE         0x6C
#define DW_IC_STATUS         0x70
#define DW_IC_TXFLR          0x74
#define DW_IC_RXFLR          0x78
#define DW_IC_SDA_HOLD       0x7C
#define DW_IC_TX_ABRT_SOURCE 0x80
#define DW_IC_ENABLE_STATUS  0x9C
#define DW_IC_COMP_PARAM_1   0xF4
#define DW_IC_COMP_VERSION   0xF8
#define DW_IC_COMP_TYPE      0xFC

#define DW_TIPO_DESIGNWARE   0x44570140u   /* IC_COMP_TYPE: «DW» 0x0140 */
#define DW_VERSAO_SDA_HOLD   0x3131312Au   /* «111*»: desde la 1.11a existe IC_SDA_HOLD */

/* IC_CON */
#define DW_CON_MESTRE        (1u << 0)
#define DW_CON_VEL_SS        (1u << 1)
#define DW_CON_VEL_FS        (2u << 1)
#define DW_CON_REINICIO      (1u << 5)
#define DW_CON_SEM_ESCRAVO   (1u << 6)
/* IC_DATA_CMD */
#define DW_CMD_LER           (1u << 8)
#define DW_CMD_PARAR         (1u << 9)
#define DW_CMD_REINICIAR     (1u << 10)
/* IC_RAW_INTR_STAT */
#define DW_INT_TX_ABRT       (1u << 6)
#define DW_INT_STOP_DET      (1u << 9)
/* IC_STATUS */
#define DW_ST_ATIVO          (1u << 0)
#define DW_ST_TFNF           (1u << 1)
#define DW_ST_RFNE           (1u << 3)
#define DW_ST_MST_ATIVO      (1u << 5)
/* IC_TX_ABRT_SOURCE: los motivos que más se ven */
#define DW_ABRT_7B_NACK      (1u << 0)    /* nadie respondió a la dirección */
#define DW_ABRT_TXDATA_NACK  (1u << 3)    /* el dispositivo no aceptó un byte */
#define DW_ABRT_PERDEU_BUS   (1u << 12)   /* otro maestro (o ruido) se quedó con el bus */

/* ------------------------------------------------------------ cuentas del reloj */

/* Cuentas de SCL alto y bajo para un reloj de entrada de clk_khz (la fórmula de la «condición 0»
 * del databook: alto = clk * (t_alto + t_caída) - 8, bajo = clk * (t_bajo + t_caída) - 1, con los
 * tiempos en ns). Solo cuentas de 32 bits: clk_khz * ns cabe hasta ~800 MHz con 5 us. */
static inline uint32_t dw_cuenta_alta(uint32_t clk_khz, uint32_t t_ns, uint32_t tf_ns)
{
    uint32_t c = (clk_khz * (t_ns + tf_ns) + 500000u) / 1000000u;
    return c > 8 ? c - 8 : 1;
}
static inline uint32_t dw_cuenta_baixa(uint32_t clk_khz, uint32_t t_ns, uint32_t tf_ns)
{
    uint32_t c = (clk_khz * (t_ns + tf_ns) + 500000u) / 1000000u;
    return c > 1 ? c - 1 : 1;
}

typedef struct {
    uint32_t ss_hcnt, ss_lcnt, fs_hcnt, fs_lcnt;
    uint32_t sda_hold;     /* valor de IC_SDA_HOLD (0 = no tocarlo) */
} dw_tempos_t;

/* Las cuentas para un reloj supuesto (sin las de ACPI): modo normal (100 kHz: 4,0/4,7 us) y rápido
 * (400 kHz: 0,6/1,3 us), con 300 ns de caída y 230 ns de mantenimiento de SDA (lo que usa Linux en
 * los LPSS de Intel). Con un reloj supuesto más alto que el real, el bus solo va más despacio. */
static inline void dw_tempos_calcular(uint32_t clk_khz, dw_tempos_t *t)
{
    t->ss_hcnt = dw_cuenta_alta(clk_khz, 4000, 300);
    t->ss_lcnt = dw_cuenta_baixa(clk_khz, 4700, 300);
    t->fs_hcnt = dw_cuenta_alta(clk_khz, 600, 300);
    t->fs_lcnt = dw_cuenta_baixa(clk_khz, 1300, 300);
    t->sda_hold = (clk_khz * 230u + 500000u) / 1000000u;
}

/* IC_SDA_HOLD: los 16 bits bajos son el mantenimiento al transmitir; si los altos (al recibir) son
 * 0, se pone 1 (como hacen los drivers que lo programan). */
static inline uint32_t dw_sda_hold_valor(uint32_t v)
{
    if (!(v & 0x00FF0000u)) v |= 1u << 16;
    return v;
}

/* Hasta dónde se puede fiar uno de unas cuentas (de ACPI o calculadas): ni 0 ni absurdas. */
static inline bool dw_cuentas_ok(uint32_t hcnt, uint32_t lcnt)
{
    return hcnt >= 6 && hcnt <= 0xFFFF && lcnt >= 8 && lcnt <= 0xFFFF;
}

/* ------------------------------------------------------------ una transferencia */

typedef struct {
    uint32_t (*ler)(void *ctx, uint32_t reg);
    void     (*escrever)(void *ctx, uint32_t reg, uint32_t v);
    bool     (*vencido)(void *ctx);   /* el plazo de la transferencia ha pasado (y hace una pausa corta) */
    void     *ctx;
    uint32_t fifo_tx, fifo_rx;        /* profundidad de las colas (IC_COMP_PARAM_1) */
    uint32_t con;                     /* IC_CON que se programa (maestro, velocidad, reinicio) */
    /* diagnóstico de la última transferencia */
    uint32_t ultimo_abort;            /* IC_TX_ABRT_SOURCE */
    uint32_t ultimo_estado;           /* IC_STATUS al fallar */
} dw_i2c_t;

#define DW_OK          0
#define DW_ERRO_PRAZO  (-1)   /* no terminó a tiempo */
#define DW_ERRO_ABORT  (-2)   /* el controlador abortó (NACK, bus perdido...): ver ultimo_abort */
#define DW_ERRO_OCUPADO (-3)  /* el controlador no se dejaba desactivar */
#define DW_ERRO_ARG    (-4)

static inline uint32_t dw_le(dw_i2c_t *c, uint32_t r) { return c->ler(c->ctx, r); }
static inline void dw_escreve(dw_i2c_t *c, uint32_t r, uint32_t v) { c->escrever(c->ctx, r, v); }

/* Desactiva el controlador (hace falta para cambiar IC_TAR o IC_CON) y espera a que lo esté. */
static inline int dw_desativar(dw_i2c_t *c)
{
    dw_escreve(c, DW_IC_ENABLE, 0);
    while (dw_le(c, DW_IC_ENABLE_STATUS) & 1) {
        if (c->vencido(c->ctx)) return DW_ERRO_OCUPADO;
        dw_escreve(c, DW_IC_ENABLE, 0);
    }
    return DW_OK;
}

/* Escribe nesc bytes y después (con reinicio) lee nler bytes del dispositivo de 7 bits «end». Una de
 * las dos partes puede faltar (nesc = 0: solo leer; nler = 0: solo escribir). La condición de parada
 * va con el último byte: entre medias, si la cola de transmisión se vacía, el controlador mantiene el
 * reloj bajo (no suelta el bus). Quien llama pone el plazo (vencido). */
static inline int dw_transferir(dw_i2c_t *c, uint16_t end, const uint8_t *esc, int nesc, uint8_t *lei, int nler)
{
    int total = nesc + nler;
    if (total <= 0 || nesc < 0 || nler < 0 || end > 0x7F) return DW_ERRO_ARG;
    c->ultimo_abort = 0;
    c->ultimo_estado = 0;
    /* que no quede nada de antes: el bus libre y el controlador parado */
    while (dw_le(c, DW_IC_STATUS) & DW_ST_MST_ATIVO) {
        if (c->vencido(c->ctx)) { c->ultimo_estado = dw_le(c, DW_IC_STATUS); return DW_ERRO_OCUPADO; }
    }
    int r = dw_desativar(c);
    if (r) return r;
    dw_escreve(c, DW_IC_CON, c->con);
    dw_escreve(c, DW_IC_TAR, end);
    dw_escreve(c, DW_IC_INTR_MASK, 0);   /* por sondeo: ninguna interrupción */
    (void)dw_le(c, DW_IC_CLR_INTR);
    dw_escreve(c, DW_IC_ENABLE, 1);

    int env = 0, rec = 0;
    uint32_t ftx = c->fifo_tx ? c->fifo_tx : 1, frx = c->fifo_rx ? c->fifo_rx : 1;
    bool parou = false;
    for (;;) {
        uint32_t raw = dw_le(c, DW_IC_RAW_INTR_STAT);
        if (raw & DW_INT_TX_ABRT) {
            c->ultimo_abort = dw_le(c, DW_IC_TX_ABRT_SOURCE);
            c->ultimo_estado = dw_le(c, DW_IC_STATUS);
            (void)dw_le(c, DW_IC_CLR_TX_ABRT);
            (void)dw_le(c, DW_IC_CLR_STOP_DET);
            (void)dw_desativar(c);
            return DW_ERRO_ABORT;
        }
        if (raw & DW_INT_STOP_DET) parou = true;
        /* a la cola de transmisión: bytes que escribir y órdenes de lectura, sin pedir más lecturas
         * de las que caben en la cola de recepción */
        uint32_t txflr = dw_le(c, DW_IC_TXFLR);
        while (env < total && txflr < ftx) {
            if (env >= nesc && (uint32_t)(env - nesc - rec) >= frx) break;
            uint32_t cmd;
            if (env < nesc) cmd = esc[env];
            else {
                cmd = DW_CMD_LER;
                if (env == nesc && nesc > 0) cmd |= DW_CMD_REINICIAR;
            }
            if (env == total - 1) cmd |= DW_CMD_PARAR;
            dw_escreve(c, DW_IC_DATA_CMD, cmd);
            env++;
            txflr++;
        }
        /* lo recibido */
        uint32_t rxflr = dw_le(c, DW_IC_RXFLR);
        while (rxflr-- > 0 && rec < nler) lei[rec++] = (uint8_t)dw_le(c, DW_IC_DATA_CMD);
        if (env == total && rec == nler && parou) break;
        if (c->vencido(c->ctx)) {
            c->ultimo_estado = dw_le(c, DW_IC_STATUS);
            (void)dw_desativar(c);
            return DW_ERRO_PRAZO;
        }
    }
    (void)dw_le(c, DW_IC_CLR_STOP_DET);
    return DW_OK;
}

#endif
