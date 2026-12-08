// SPDX-License-Identifier: GPL-3.0-only
/* i2c_hid_unidad.c - prueba en el PC del panel táctil por I2C-HID (D514, h514 unidad).
 *
 * QEMU no emula ni el LPSS de Intel ni un dispositivo HID over I2C: aquí hay un controlador
 * DesignWare simulado (registros, colas de transmisión y recepción con su profundidad, condición de
 * parada, abortos por NACK) con un panel HID over I2C simulado detrás (descriptor HID, descriptor de
 * informe de un panel de precisión con modo ratón, órdenes RESET, SET_POWER y SET_REPORT, registro
 * de entrada). Se comprueba:
 *   - las cuentas del reloj y el valor de IC_SDA_HOLD;
 *   - dw_transferir: escribir + leer con reinicio, solo leer, solo escribir, colas pequeñas
 *     (refrescar la cola sin pasarse), NACK de la dirección y plazo vencido;
 *   - el descriptor HID, las órdenes (bytes exactos, también con identificador >= 15);
 *   - el analizador con Feature y colecciones (hid_analisar_tudo), el panel de precisión y el ratón
 *     extraídos, el informe del modo de entrada (lo que recibe el panel);
 *   - decodificar informes del panel de precisión (uno y dos dedos, palma, «hybrid» en dos informes,
 *     clickpad con la esquina derecha) y del ratón, y los gestos de painel_logica.h encima: mover,
 *     toque = clic, dos dedos = rueda.
 * gcc -O1 -Wall -Wextra -DSAGUI_HOST -Ikernel/inc tests/i2c_hid_unidad.c kernel/lib/hid_informe.c */
#include <stdio.h>
#include <string.h>
#include "../kernel/dispositivos/dw_i2c_logica.h"
#include "../kernel/dispositivos/i2c_hid_logica.h"

static int falhas, checagens;
#define CHECA(c, ...) do { checagens++; if (!(c)) { falhas++; printf("FALLO (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ------------------------------------------------------------ el descriptor de informe */

/* Panel de precisión con 2 dedos por informe (id 1), Feature de máximo de contactos (id 2), modo de
 * entrada (id 3), informe selectivo (id 4) y un ratón (id 5). Unidades: cm con exponente -2. */
#define DEDO \
    0x09, 0x22, 0xA1, 0x02, \
    0x15, 0x00, 0x25, 0x01, 0x09, 0x47, 0x09, 0x42, 0x95, 0x02, 0x75, 0x01, 0x81, 0x02, \
    0x95, 0x01, 0x75, 0x03, 0x25, 0x05, 0x09, 0x51, 0x81, 0x02, \
    0x75, 0x01, 0x95, 0x03, 0x81, 0x03, \
    0x05, 0x01, 0x15, 0x00, 0x26, 0xE4, 0x0B, 0x75, 0x10, 0x55, 0x0E, 0x65, 0x11, 0x09, 0x30, \
    0x35, 0x00, 0x46, 0x2E, 0x04, 0x95, 0x01, 0x81, 0x02, \
    0x46, 0x9C, 0x02, 0x26, 0x6E, 0x07, 0x09, 0x31, 0x81, 0x02, \
    0x05, 0x0D, 0xC0

static const uint8_t rel_ptp[] = {
    0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01,
    DEDO, DEDO,
    0x55, 0x0C, 0x66, 0x01, 0x10, 0x47, 0xFF, 0xFF, 0x00, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00, 0x75, 0x10, 0x95, 0x01,
    0x05, 0x0D, 0x09, 0x56, 0x81, 0x02,                                   /* tiempo de barrido, 16 bits */
    0x09, 0x54, 0x25, 0x7F, 0x95, 0x01, 0x75, 0x08, 0x81, 0x02,           /* número de contactos */
    0x05, 0x09, 0x09, 0x01, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, /* botón 1 */
    0x95, 0x07, 0x81, 0x03,
    0x05, 0x0D, 0x85, 0x02, 0x09, 0x55, 0x09, 0x59, 0x75, 0x04, 0x95, 0x02, 0x25, 0x0F, 0xB1, 0x02,
    0xC0,
    0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01, 0x85, 0x03, 0x09, 0x22, 0xA1, 0x02, 0x09, 0x52, 0x15, 0x00, 0x25, 0x0A,
    0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0,
    0x09, 0x22, 0xA1, 0x00, 0x85, 0x04, 0x09, 0x57, 0x09, 0x58, 0x75, 0x01, 0x95, 0x02, 0x25, 0x01, 0xB1, 0x02,
    0x95, 0x06, 0xB1, 0x03, 0xC0,
    0xC0,
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x05, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x02,
    0x15, 0x00, 0x25, 0x01, 0x95, 0x02, 0x75, 0x01, 0x81, 0x02, 0x95, 0x06, 0x81, 0x03, 0x05, 0x01, 0x09, 0x30,
    0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06, 0xC0, 0xC0,
};

/* Un informe del panel: id 1, dos dedos (confianza, punta, id, x, y), tiempo, contactos, botón. */
typedef struct { int conf, ponta, id, x, y; } dedo_t;
static int informe_ptp(uint8_t *b, const dedo_t *d, int nd, int tempo, int cont, int botao)
{
    int n = 0;
    b[n++] = 1;
    for (int k = 0; k < 2; k++) {
        dedo_t z = { 0, 0, 0, 0, 0 };
        const dedo_t *f = k < nd ? &d[k] : &z;
        b[n++] = (uint8_t)((f->conf & 1) | (f->ponta & 1) << 1 | (f->id & 7) << 2);
        b[n++] = (uint8_t)f->x; b[n++] = (uint8_t)(f->x >> 8);
        b[n++] = (uint8_t)f->y; b[n++] = (uint8_t)(f->y >> 8);
    }
    b[n++] = (uint8_t)tempo; b[n++] = (uint8_t)(tempo >> 8);
    b[n++] = (uint8_t)cont;
    b[n++] = (uint8_t)(botao & 1);
    return n;
}

/* ------------------------------------------------------------ el panel simulado */

#define REG_DESC  0x0020
#define REG_REL   0x0021
#define REG_ENT   0x0022
#define REG_CMD   0x0023
#define REG_DADOS 0x0024
#define END_PANEL 0x2C

typedef struct {
    uint8_t  esc[256]; int nesc;        /* lo escrito en esta transacción */
    const uint8_t *resp; int nresp, pos;   /* lo que se responde al leer */
    uint8_t  ent[64]; int nent;         /* el informe pendiente (con los 2 bytes de tamaño) */
    uint8_t  ult_cmd[256]; int nult;    /* la última orden recibida */
    int      resets, energia, set_reports;
    uint8_t  desc[30];
    uint8_t  zero[2];
} panel_sim_t;

static panel_sim_t pan;

static void pan_iniciar(void)
{
    memset(&pan, 0, sizeof pan);
    uint16_t v[15] = { 30, 0x0100, sizeof rel_ptp, REG_REL, REG_ENT, 34, 0, 0, REG_CMD, REG_DADOS, 0x06CB, 0xCE26, 0x0010, 0, 0 };
    for (int i = 0; i < 15; i++) { pan.desc[2 * i] = (uint8_t)v[i]; pan.desc[2 * i + 1] = (uint8_t)(v[i] >> 8); }
}

static void pan_poner_informe(const uint8_t *r, int n)
{
    pan.ent[0] = (uint8_t)(n + 2); pan.ent[1] = 0;
    memcpy(pan.ent + 2, r, (size_t)n);
    pan.nent = n + 2;
}

/* fin de la parte de escritura (por reinicio o por parada) */
static void pan_fim_escrita(bool parada)
{
    if (pan.nesc >= 2) {
        uint16_t reg = (uint16_t)(pan.esc[0] | pan.esc[1] << 8);
        if (reg == REG_DESC) { pan.resp = pan.desc; pan.nresp = 30; }
        else if (reg == REG_REL) { pan.resp = rel_ptp; pan.nresp = sizeof rel_ptp; }
        else if (reg == REG_CMD && parada) {
            memcpy(pan.ult_cmd, pan.esc, (size_t)pan.nesc);
            pan.nult = pan.nesc;
            uint8_t op = pan.esc[3] & 0x0F;
            if (op == 1) { pan.resets++; pan.ent[0] = pan.ent[1] = 0; pan.nent = 2; }
            else if (op == 8) pan.energia = pan.esc[2] & 3;
            else if (op == 3) pan.set_reports++;
        }
    }
    pan.pos = 0;
    pan.nesc = 0;
}

static uint8_t pan_ler_byte(void)
{
    if (pan.resp) return pan.pos < pan.nresp ? pan.resp[pan.pos++] : 0;
    /* lectura sin registro: el registro de entrada */
    if (pan.nent) {
        uint8_t b = pan.pos < pan.nent ? pan.ent[pan.pos] : 0;
        pan.pos++;
        return b;
    }
    pan.pos++;
    return 0;   /* nada pendiente: tamaño 0 */
}

/* ------------------------------------------------------------ el DesignWare simulado */

typedef struct {
    uint32_t reg[64];
    uint32_t tx[256]; int ntx;
    uint8_t  rx[256]; int nrx;
    int      prof_tx, prof_rx;
    bool     em_curso, lendo, ativo;
    uint32_t raw, abrt;
    int      transbordos;           /* veces que se escribió con la cola llena (error del driver) */
    int      rx_perdidos;           /* bytes que no cabían en la cola de recepción */
    int      bytes_por_paso;        /* cuánto avanza el bus en cada acceso */
    bool     mudo;                  /* el bus no avanza (para el plazo) */
    int      voltas, max_voltas;
} dw_sim_t;

static dw_sim_t sim;

static void sim_iniciar(int prof_tx, int prof_rx, int vel)
{
    memset(&sim, 0, sizeof sim);
    sim.prof_tx = prof_tx; sim.prof_rx = prof_rx; sim.bytes_por_paso = vel;
    sim.reg[DW_IC_COMP_TYPE / 4] = DW_TIPO_DESIGNWARE;
}

static void sim_passo(void)
{
    if (!sim.ativo || sim.mudo) return;
    for (int k = 0; k < sim.bytes_por_paso && sim.ntx > 0; k++) {
        uint32_t c = sim.tx[0];
        memmove(sim.tx, sim.tx + 1, (size_t)(--sim.ntx) * sizeof sim.tx[0]);
        bool ler = c & DW_CMD_LER;
        if (!sim.em_curso) {
            sim.em_curso = true;
            sim.lendo = false;
            pan.resp = 0; pan.pos = 0; pan.nesc = 0;
            if ((sim.reg[DW_IC_TAR / 4] & 0x3FF) != END_PANEL) {
                sim.raw |= DW_INT_TX_ABRT | DW_INT_STOP_DET;
                sim.abrt = DW_ABRT_7B_NACK;
                sim.ntx = 0;
                sim.em_curso = false;
                return;
            }
        }
        if (ler && !sim.lendo) { pan_fim_escrita(false); sim.lendo = true; }
        if (ler) {
            uint8_t b = pan_ler_byte();
            if (sim.nrx < sim.prof_rx) sim.rx[sim.nrx++] = b; else sim.rx_perdidos++;
        } else if (pan.nesc < (int)sizeof pan.esc) pan.esc[pan.nesc++] = (uint8_t)c;
        if (c & DW_CMD_PARAR) {
            if (!sim.lendo) pan_fim_escrita(true);
            else { pan.resp = 0; pan.pos = 0; }
            if (sim.lendo && !pan.resp && pan.nent) { /* el informe ya se leyó */ }
            sim.em_curso = false;
            sim.lendo = false;
            sim.raw |= DW_INT_STOP_DET;
        }
    }
}

static uint32_t sim_ler(void *c, uint32_t r)
{
    (void)c;
    sim_passo();
    switch (r) {
    case DW_IC_DATA_CMD: {
        if (!sim.nrx) return 0;
        uint8_t b = sim.rx[0];
        memmove(sim.rx, sim.rx + 1, (size_t)--sim.nrx);
        return b;
    }
    case DW_IC_RAW_INTR_STAT: return sim.raw;
    case DW_IC_TX_ABRT_SOURCE: return sim.abrt;
    case DW_IC_CLR_TX_ABRT: sim.raw &= ~DW_INT_TX_ABRT; return 0;
    case DW_IC_CLR_STOP_DET: sim.raw &= ~DW_INT_STOP_DET; return 0;
    case DW_IC_CLR_INTR: sim.raw = 0; return 0;
    case DW_IC_TXFLR: return (uint32_t)sim.ntx;
    case DW_IC_RXFLR: return (uint32_t)sim.nrx;
    case DW_IC_STATUS: return (sim.em_curso ? DW_ST_MST_ATIVO | DW_ST_ATIVO : 0) | (sim.ntx < sim.prof_tx ? DW_ST_TFNF : 0) |
                              (sim.nrx ? DW_ST_RFNE : 0);
    case DW_IC_ENABLE_STATUS: return sim.ativo ? 1 : 0;
    default: return sim.reg[(r / 4) & 63];
    }
}

static void sim_escrever(void *c, uint32_t r, uint32_t v)
{
    (void)c;
    if (r == DW_IC_DATA_CMD) {
        if (!sim.ativo || sim.ntx >= sim.prof_tx) { sim.transbordos++; return; }
        sim.tx[sim.ntx++] = v;
        return;
    }
    if (r == DW_IC_ENABLE) {
        sim.ativo = v & 1;
        if (!sim.ativo) { sim.ntx = 0; sim.nrx = 0; sim.em_curso = false; }
        return;
    }
    if ((r == DW_IC_TAR || r == DW_IC_CON) && sim.ativo) sim.transbordos++;   /* solo con el controlador parado */
    sim.reg[(r / 4) & 63] = v;
}

static bool sim_vencido(void *c)
{
    (void)c;
    return ++sim.voltas > sim.max_voltas;
}

static dw_i2c_t bus;

static void bus_iniciar(int prof)
{
    bus.ler = sim_ler; bus.escrever = sim_escrever; bus.vencido = sim_vencido; bus.ctx = 0;
    bus.fifo_tx = (uint32_t)prof; bus.fifo_rx = (uint32_t)prof;
    bus.con = DW_CON_MESTRE | DW_CON_REINICIO | DW_CON_SEM_ESCRAVO | DW_CON_VEL_FS;
}

static int xfer(const uint8_t *e, int ne, uint8_t *l, int nl)
{
    sim.voltas = 0;
    sim.max_voltas = 100000;
    return dw_transferir(&bus, END_PANEL, e, ne, l, nl);
}

/* ------------------------------------------------------------ pruebas */

static void prova_tempos(void)
{
    dw_tempos_t t;
    dw_tempos_calcular(120000, &t);
    CHECA(t.fs_hcnt == 100 && t.fs_lcnt == 191, "400 kHz a 120 MHz: %u/%u", t.fs_hcnt, t.fs_lcnt);
    CHECA(t.ss_hcnt == 508 && t.ss_lcnt == 599, "100 kHz a 120 MHz: %u/%u", t.ss_hcnt, t.ss_lcnt);
    CHECA(t.sda_hold == 28, "SDA 230 ns a 120 MHz: %u", t.sda_hold);
    dw_tempos_calcular(216000, &t);
    /* período a 216 MHz: (h + 8 + l + 1) / 216 MHz >= 2,5 us (400 kHz) */
    CHECA((t.fs_hcnt + t.fs_lcnt + 9) * 1000 / 216 >= 2500, "400 kHz a 216 MHz no pasa de 400 kHz");
    CHECA(dw_sda_hold_valor(28) == 0x1001C && dw_sda_hold_valor(0x50001C) == 0x50001C, "IC_SDA_HOLD");
    CHECA(dw_cuentas_ok(100, 191) && !dw_cuentas_ok(0, 191) && !dw_cuentas_ok(100, 0x10000), "cuentas fiables");
}

static void prova_transferencias(void)
{
    uint8_t b[700];
    pan_iniciar();
    sim_iniciar(64, 64, 3);
    bus_iniciar(64);
    uint8_t reg[2] = { (uint8_t)REG_DESC, (uint8_t)(REG_DESC >> 8) };
    int r = xfer(reg, 2, b, 30);
    CHECA(r == DW_OK && !memcmp(b, pan.desc, 30), "escribir el registro y leer el descriptor HID (r %d)", r);
    CHECA(sim.transbordos == 0 && sim.rx_perdidos == 0, "sin pasarse de las colas");
    /* colas de 4: el descriptor de informe entero, refrescando la cola */
    sim_iniciar(4, 4, 1);
    bus_iniciar(4);
    reg[0] = (uint8_t)REG_REL; reg[1] = (uint8_t)(REG_REL >> 8);
    memset(b, 0xEE, sizeof b);
    r = xfer(reg, 2, b, sizeof rel_ptp);
    CHECA(r == DW_OK && !memcmp(b, rel_ptp, sizeof rel_ptp), "descriptor de informe con colas de 4 (r %d)", r);
    CHECA(sim.transbordos == 0 && sim.rx_perdidos == 0, "colas de 4: ni transmisión llena ni recepción perdida (%d, %d)",
          sim.transbordos, sim.rx_perdidos);
    /* solo leer (el registro de entrada) */
    uint8_t inf[20];
    dedo_t d1 = { 1, 1, 0, 1000, 800 };
    int ni = informe_ptp(inf, &d1, 1, 100, 1, 0);
    pan_poner_informe(inf, ni);
    sim_iniciar(64, 64, 2);
    bus_iniciar(64);
    r = xfer(0, 0, b, 34);
    CHECA(r == DW_OK && b[0] == ni + 2 && !memcmp(b + 2, inf, (size_t)ni), "leer el registro de entrada");
    /* solo escribir: RESET */
    ihid_desc_t hd;
    CHECA(ihid_desc_ler(pan.desc, 30, &hd) == 0, "descriptor HID válido");
    uint8_t c[16];
    int nc = ihid_cmd_reset(c, &hd);
    r = xfer(c, nc, 0, 0);
    CHECA(r == DW_OK && pan.resets == 1, "RESET llega al panel");
    /* NACK: otra dirección */
    sim.voltas = 0; sim.max_voltas = 100000;
    r = dw_transferir(&bus, 0x15, reg, 2, b, 30);
    CHECA(r == DW_ERRO_ABORT && (bus.ultimo_abort & DW_ABRT_7B_NACK), "NACK de la dirección: abortada (r %d, %08x)", r,
          bus.ultimo_abort);
    r = xfer(reg, 2, b, 30);
    CHECA(r == DW_OK, "tras el NACK, la siguiente va bien");
    /* plazo: el bus no avanza */
    sim.mudo = true;
    sim.voltas = 0; sim.max_voltas = 500;
    r = dw_transferir(&bus, END_PANEL, reg, 2, b, 30);
    CHECA(r == DW_ERRO_PRAZO || r == DW_ERRO_OCUPADO, "bus parado: se vence el plazo (r %d)", r);
    sim.mudo = false;
    CHECA(dw_transferir(&bus, 0x80, reg, 2, b, 1) == DW_ERRO_ARG, "dirección de 10 bits rechazada");
}

static void prova_ordens(void)
{
    ihid_desc_t hd;
    pan_iniciar();
    CHECA(ihid_desc_ler(pan.desc, 30, &hd) == 0 && hd.vid == 0x06CB && hd.pid == 0xCE26 && hd.max_ent == 34, "campos del descriptor");
    uint8_t mal[30];
    memcpy(mal, pan.desc, 30);
    mal[0] = 28;
    CHECA(ihid_desc_ler(mal, 30, &hd) != 0, "descriptor con tamaño 28: no válido");
    ihid_desc_ler(pan.desc, 30, &hd);
    uint8_t b[32];
    int n = ihid_cmd_reset(b, &hd);
    CHECA(n == 4 && b[0] == 0x23 && b[1] == 0 && b[2] == 0x00 && b[3] == 0x01, "RESET = 23 00 00 01");
    n = ihid_cmd_energia(b, &hd, true);
    CHECA(n == 4 && b[2] == 0x00 && b[3] == 0x08, "SET_POWER(ON) = .. 00 08");
    n = ihid_cmd_energia(b, &hd, false);
    CHECA(n == 4 && b[2] == 0x01 && b[3] == 0x08, "SET_POWER(SLEEP) = .. 01 08");
    uint8_t d[1] = { 3 };
    n = ihid_cmd_set_report(b, sizeof b, &hd, IHID_TIPO_CARACT, 3, d, 1);
    static const uint8_t esp[] = { 0x23, 0x00, 0x33, 0x03, 0x24, 0x00, 0x04, 0x00, 0x03, 0x03 };
    CHECA(n == (int)sizeof esp && !memcmp(b, esp, sizeof esp), "SET_REPORT Feature 3 = 23 00 33 03 24 00 04 00 03 03");
    n = ihid_cmd_set_report(b, sizeof b, &hd, IHID_TIPO_CARACT, 20, d, 1);
    static const uint8_t esp20[] = { 0x23, 0x00, 0x3F, 0x03, 0x14, 0x24, 0x00, 0x04, 0x00, 0x14, 0x03 };
    CHECA(n == (int)sizeof esp20 && !memcmp(b, esp20, sizeof esp20), "SET_REPORT con identificador 20 (byte extra)");
    n = ihid_cmd_get_report(b, &hd, IHID_TIPO_CARACT, 2);
    CHECA(n == 6 && b[2] == 0x32 && b[3] == 0x02 && b[4] == 0x24, "GET_REPORT Feature 2");
    uint8_t e[4] = { 0, 0, 0, 0 };
    CHECA(ihid_entrada_tam(e, 4, &hd) == 0, "tamaño 0 = nada");
    e[0] = 0xFF; e[1] = 0xFF;
    CHECA(ihid_entrada_tam(e, 4, &hd) == 0, "FFFF = nada");
    e[0] = 40; e[1] = 0;
    CHECA(ihid_entrada_tam(e, 64, &hd) == -1, "tamaño mayor que wMaxInputLength: inválido");
    e[0] = 17; e[1] = 0;
    CHECA(ihid_entrada_tam(e, 34, &hd) == 15, "tamaño 17 = 15 bytes de informe");
}

static hid_desc_t campos;
static ihid_ptp_t ptp;
static ihid_rato_t rato;

/* D514: el descriptor de informe real del panel Synaptics 06cb:ce2b (SYNP1F15) del LIFEBOOK U7411, leído por
 * I2C en la máquina (669 bytes): lleva un Feature del fabricante de 256 bytes («96 00 01») que el analizador
 * rechazaba (más de 255 valores) y dejaba el panel sin iniciar. */
static const uint8_t rel_u7411[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19, 0x01,
    0x29, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02, 0x95, 0x06, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
    0xC0, 0xC0, 0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x03, 0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x15, 0x00, 0x25, 0x01, 0x09, 0x47, 0x09, 0x42, 0x95, 0x02, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01,
    0x75, 0x03, 0x25, 0x05, 0x09, 0x51, 0x81, 0x02, 0x75, 0x01, 0x95, 0x03, 0x81, 0x03, 0x05, 0x01,
    0x15, 0x00, 0x26, 0x6B, 0x04, 0x75, 0x10, 0x55, 0x0E, 0x65, 0x11, 0x09, 0x30, 0x35, 0x00, 0x46,
    0xAE, 0x03, 0x95, 0x01, 0x81, 0x02, 0x46, 0xBA, 0x01, 0x26, 0x12, 0x02, 0x09, 0x31, 0x81, 0x02,
    0xC0, 0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02, 0x15, 0x00, 0x25, 0x01, 0x09, 0x47, 0x09, 0x42, 0x95,
    0x02, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x03, 0x25, 0x05, 0x09, 0x51, 0x81, 0x02, 0x75,
    0x01, 0x95, 0x03, 0x81, 0x03, 0x05, 0x01, 0x15, 0x00, 0x26, 0x6B, 0x04, 0x75, 0x10, 0x55, 0x0E,
    0x65, 0x11, 0x09, 0x30, 0x35, 0x00, 0x46, 0xAE, 0x03, 0x95, 0x01, 0x81, 0x02, 0x46, 0xBA, 0x01,
    0x26, 0x12, 0x02, 0x09, 0x31, 0x81, 0x02, 0xC0, 0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02, 0x15, 0x00,
    0x25, 0x01, 0x09, 0x47, 0x09, 0x42, 0x95, 0x02, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x03,
    0x25, 0x05, 0x09, 0x51, 0x81, 0x02, 0x75, 0x01, 0x95, 0x03, 0x81, 0x03, 0x05, 0x01, 0x15, 0x00,
    0x26, 0x6B, 0x04, 0x75, 0x10, 0x55, 0x0E, 0x65, 0x11, 0x09, 0x30, 0x35, 0x00, 0x46, 0xAE, 0x03,
    0x95, 0x01, 0x81, 0x02, 0x46, 0xBA, 0x01, 0x26, 0x12, 0x02, 0x09, 0x31, 0x81, 0x02, 0xC0, 0x05,
    0x0D, 0x09, 0x22, 0xA1, 0x02, 0x15, 0x00, 0x25, 0x01, 0x09, 0x47, 0x09, 0x42, 0x95, 0x02, 0x75,
    0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x03, 0x25, 0x05, 0x09, 0x51, 0x81, 0x02, 0x75, 0x01, 0x95,
    0x03, 0x81, 0x03, 0x05, 0x01, 0x15, 0x00, 0x26, 0x6B, 0x04, 0x75, 0x10, 0x55, 0x0E, 0x65, 0x11,
    0x09, 0x30, 0x35, 0x00, 0x46, 0xAE, 0x03, 0x95, 0x01, 0x81, 0x02, 0x46, 0xBA, 0x01, 0x26, 0x12,
    0x02, 0x09, 0x31, 0x81, 0x02, 0xC0, 0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02, 0x15, 0x00, 0x25, 0x01,
    0x09, 0x47, 0x09, 0x42, 0x95, 0x02, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x03, 0x25, 0x05,
    0x09, 0x51, 0x81, 0x02, 0x75, 0x01, 0x95, 0x03, 0x81, 0x03, 0x05, 0x01, 0x15, 0x00, 0x26, 0x6B,
    0x04, 0x75, 0x10, 0x55, 0x0E, 0x65, 0x11, 0x09, 0x30, 0x35, 0x00, 0x46, 0xAE, 0x03, 0x95, 0x01,
    0x81, 0x02, 0x46, 0xBA, 0x01, 0x26, 0x12, 0x02, 0x09, 0x31, 0x81, 0x02, 0xC0, 0x05, 0x0D, 0x55,
    0x0C, 0x66, 0x01, 0x10, 0x47, 0xFF, 0xFF, 0x00, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00, 0x75, 0x10,
    0x95, 0x01, 0x09, 0x56, 0x81, 0x02, 0x09, 0x54, 0x25, 0x7F, 0x95, 0x01, 0x75, 0x08, 0x81, 0x02,
    0x05, 0x09, 0x09, 0x02, 0x09, 0x03, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02, 0x95, 0x06,
    0x81, 0x03, 0x05, 0x0D, 0x85, 0x08, 0x09, 0x55, 0x75, 0x04, 0x95, 0x01, 0x25, 0x0F, 0xB1, 0x02,
    0x95, 0x01, 0xB1, 0x03, 0x85, 0x0D, 0x09, 0x60, 0x75, 0x01, 0x95, 0x01, 0x15, 0x00, 0x25, 0x01,
    0xB1, 0x02, 0x95, 0x07, 0xB1, 0x03, 0x85, 0x07, 0x06, 0x00, 0xFF, 0x09, 0xC5, 0x15, 0x00, 0x26,
    0xFF, 0x00, 0x75, 0x08, 0x96, 0x00, 0x01, 0xB1, 0x02, 0xC0, 0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01,
    0x85, 0x04, 0x09, 0x22, 0xA1, 0x02, 0x09, 0x52, 0x15, 0x00, 0x25, 0x0A, 0x75, 0x08, 0x95, 0x01,
    0xB1, 0x02, 0xC0, 0x09, 0x22, 0xA1, 0x00, 0x85, 0x06, 0x09, 0x57, 0x09, 0x58, 0x75, 0x01, 0x95,
    0x02, 0x25, 0x01, 0xB1, 0x02, 0x95, 0x06, 0xB1, 0x03, 0xC0, 0xC0, 0x06, 0x00, 0xFF, 0x09, 0x01,
    0xA1, 0x01, 0x85, 0x09, 0x09, 0x02, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x14, 0x91,
    0x02, 0x85, 0x0A, 0x09, 0x03, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x14, 0x91, 0x02,
    0x85, 0x0B, 0x09, 0x04, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x3D, 0x81, 0x02, 0x85,
    0x0C, 0x09, 0x05, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x3D, 0x81, 0x02, 0x85, 0x0F,
    0x09, 0x06, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x03, 0xB1, 0x02, 0x85, 0x0E, 0x09,
    0x07, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0,
};

static void prova_descritor(void)
{
    int n = hid_analisar_tudo(rel_ptp, sizeof rel_ptp, &campos);
    CHECA(n > 0, "descriptor analizado (%d campos)", n);
    /* hid_analisar (solo entrada) no ve los Feature */
    static hid_desc_t solo;
    int ns = hid_analisar(rel_ptp, sizeof rel_ptp, &solo);
    int car = 0;
    for (int i = 0; i < campos.n; i++) car += campos.c[i].caract;
    CHECA(ns == n - car && car >= 4, "hid_analisar sin los Feature (%d entrada, %d Feature)", ns, car);
    CHECA(hid_tamanho_informe(&campos, 1, false) == 15, "informe 1: 15 bytes (%d)", hid_tamanho_informe(&campos, 1, false));
    CHECA(hid_tamanho_informe(&campos, 3, true) == 2, "Feature 3: 2 bytes");
    CHECA(hid_tamanho_informe(&campos, 5, false) == 5, "ratón: 5 bytes");
    ihid_extrair(&campos, &ptp, &rato);
    CHECA(ptp.ok && ptp.id == 1 && ptp.n_dedos == 2, "panel de precisión: informe 1, 2 dedos (%d, %d, %d)", ptp.ok, ptp.id, ptp.n_dedos);
    CHECA(ptp.xlmax == 3044 && ptp.ylmax == 1902, "rango %d x %d", ptp.xlmax, ptp.ylmax);
    CHECA(ptp.larg_mm10 == 1070 && ptp.alt_mm10 == 668, "tamaño físico %d x %d décimas de mm", ptp.larg_mm10, ptp.alt_mm10);
    CHECA(ptp.fator_y >= 250 && ptp.fator_y <= 262, "unidades cuadradas: factor de la y %d/256", ptp.fator_y);
    CHECA(ptp.contagem.ok && ptp.tempo.ok && ptp.botao[0].ok, "contactos, tiempo y botón");
    CHECA(ptp.ident[1].ok && ptp.confianca[1].ok && ptp.x[1].bit == 8 + 40, "segundo dedo (x en el bit %u)", ptp.x[1].bit);
    CHECA(ptp.modo.ok && ptp.id_modo == 3 && ptp.tam_modo == 2, "modo de entrada en el Feature 3");
    CHECA(ptp.sup.ok && ptp.bot.ok && ptp.id_sel == 4 && ptp.tam_sel == 2, "informe selectivo en el Feature 4");
    CHECA(rato.ok && rato.id == 5 && rato.n_botoes == 2 && rato.roda.ok, "ratón en el informe 5 con rueda");
    uint8_t f[8];
    int nf = ihid_informe_modo(&ptp, f, sizeof f);
    CHECA(nf == 1 && f[0] == 3, "Feature del modo = 03 (%d, %02x)", nf, f[0]);
    nf = ihid_informe_seletivo(&ptp, f, sizeof f);
    CHECA(nf == 1 && f[0] == 3, "Feature selectivo = 03");
    /* el flujo con el panel simulado: SET_REPORT del modo */
    pan_iniciar();
    sim_iniciar(64, 64, 4);
    bus_iniciar(64);
    ihid_desc_t hd;
    ihid_desc_ler(pan.desc, 30, &hd);
    uint8_t cmd[32];
    nf = ihid_informe_modo(&ptp, f, sizeof f);
    int nc = ihid_cmd_set_report(cmd, sizeof cmd, &hd, IHID_TIPO_CARACT, ptp.id_modo, f, nf);
    CHECA(xfer(cmd, nc, 0, 0) == DW_OK && pan.set_reports == 1 && pan.nult == nc && !memcmp(pan.ult_cmd, cmd, (size_t)nc),
          "el panel recibe el SET_REPORT del modo entero");
    /* un descriptor sin panel ni ratón */
    static const uint8_t teclado[] = { 0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00,
                                       0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0xC0 };
    static hid_desc_t ct;
    ihid_ptp_t p2; ihid_rato_t r2;
    CHECA(hid_analisar_tudo(teclado, sizeof teclado, &ct) > 0, "teclado analizado");
    ihid_extrair(&ct, &p2, &r2);
    CHECA(!p2.ok && !r2.ok, "un teclado no es panel ni ratón");
    /* el del U7411: panel de precisión (informe 3, 5 dedos), modo de entrada en el Feature 4 */
    static hid_desc_t cu;
    ihid_ptp_t pu; ihid_rato_t ru;
    int nu = hid_analisar_tudo(rel_u7411, sizeof rel_u7411, &cu);
    CHECA(nu > 0, "U7411: descriptor con el Feature de 256 bytes analizado (%d)", nu);
    CHECA(hid_tamanho_informe(&cu, 7, true) == 257, "U7411: Feature 7 de 256 bytes + identificador (%d)",
          hid_tamanho_informe(&cu, 7, true));
    ihid_extrair(&cu, &pu, &ru);
    CHECA(pu.ok && pu.id == 3 && pu.n_dedos == 5, "U7411: panel de precisión en el informe 3 (%d, %d, %d dedos)",
          pu.ok, pu.id, pu.n_dedos);
    CHECA(pu.modo.ok && pu.id_modo == 4, "U7411: modo de entrada en el Feature 4 (%d, %d)", pu.modo.ok, pu.id_modo);
    CHECA(pu.sup.ok && pu.bot.ok && pu.id_sel == 6, "U7411: informe selectivo en el Feature 6");
    CHECA(ru.ok && ru.id == 2, "U7411: ratón en el informe 2");
    /* sus botones físicos: Button 2 = izquierdo y Button 3 = derecho (especificación de Microsoft) */
    {
        static ihid_ptp_estado_t eu;
        painel_quadro_t qu;
        uint8_t r[29] = { 0x03, 0x00, 0x01, 0x80, 0x00 };   /* un dedo: confianza y punta, x 256, y 128 */
        r[25] = 0x10; r[26] = 0x00; r[27] = 1;               /* tiempo, 1 contacto */
        r[28] = 0x01;                                        /* Button 2 */
        CHECA(ihid_ptp_decodificar(&pu, &eu, r, sizeof r, &qu) == 1 && qu.botoes == PNL_ESQ,
              "U7411: el botón físico izquierdo (Button 2) es el izquierdo (%u)", qu.botoes);
        r[28] = 0x02; r[25] = 0x20;                          /* Button 3 */
        CHECA(ihid_ptp_decodificar(&pu, &eu, r, sizeof r, &qu) == 1 && qu.botoes == PNL_DIR,
              "U7411: el botón físico derecho (Button 3) es el derecho (%u)", qu.botoes);
        r[28] = 0x00; r[25] = 0x30;
        CHECA(ihid_ptp_decodificar(&pu, &eu, r, sizeof r, &qu) == 1 && qu.botoes == 0, "U7411: sueltos");
    }
    uint8_t roto[] = { 0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x85 };
    CHECA(hid_analisar_tudo(roto, sizeof roto, &ct) < 0, "descriptor cortado: mal formado");
}

/* ------------------------------------------------------------ informes y gestos */

static painel_modelo_t modelo;
static painel_gestos_t ges;
static painel_conf_t conf;
static ihid_ptp_estado_t est;
static int tot_dx, tot_dy, tot_rv, tot_rh;
static uint8_t botoes;
static int cliques;

static void saida(const painel_saida_t *s)
{
    for (int i = 0; i < s->n; i++) {
        tot_dx += s->e[i].dx; tot_dy += s->e[i].dy; tot_rv += s->e[i].rv; tot_rh += s->e[i].rh;
        if ((s->e[i].botoes & PNL_ESQ) && !(botoes & PNL_ESQ)) cliques++;
        botoes = s->e[i].botoes;
    }
}

static uint32_t agora;
static int quadro(const dedo_t *d, int nd, int cont, int botao, painel_quadro_t *q)
{
    uint8_t b[20];
    static int tempo;
    int n = informe_ptp(b, d, nd, tempo += 70, cont, botao);
    int r = ihid_ptp_decodificar(&ptp, &est, b + 1, n - 1, q);
    if (r == 1) {
        painel_saida_t s;
        painel_gestos_quadro(&ges, &modelo, &conf, q, agora, 0, &s);
        saida(&s);
    }
    agora += 10;
    return r;
}

static void zerar(void)
{
    tot_dx = tot_dy = tot_rv = tot_rh = 0; cliques = 0;
}

static void prova_informes(void)
{
    ihid_modelo_painel(&ptp, &modelo);
    painel_conf_padrao(&conf);
    conf.ms_teclado = 0;
    painel_gestos_iniciar(&ges);
    ihid_ptp_iniciar(&est);
    CHECA(modelo.xmax == 3044 && modelo.ymax >= 1850 && modelo.ymax <= 1960, "modelo para los gestos %d x %d", modelo.xmax, modelo.ymax);
    painel_quadro_t q;
    agora = 1000;
    /* un dedo que se mueve hacia la derecha y abajo */
    zerar();
    for (int i = 0; i < 20; i++) {
        dedo_t d = { 1, 1, 0, 1000 + i * 30, 900 + i * 10 };
        CHECA(quadro(&d, 1, 1, 0, &q) == 1 && q.dedos == 1, "cuadro de un dedo");
    }
    CHECA(q.x == 1570 && q.y >= 1070 && q.y <= 1110, "posición del dedo (%d, %d)", q.x, q.y);
    dedo_t arriba = { 1, 0, 0, 1570, 1090 };
    quadro(&arriba, 1, 1, 0, &q);
    CHECA(q.dedos == 0, "al levantar, 0 dedos");
    CHECA(tot_dx > 40 && tot_dy > 10 && tot_dy < tot_dx && cliques == 0, "mueve a la derecha y abajo sin clic (%d, %d)", tot_dx, tot_dy);
    /* toque corto: clic */
    agora += 500;
    zerar();
    dedo_t t = { 1, 1, 1, 2000, 1000 };
    quadro(&t, 1, 1, 0, &q);
    quadro(&t, 1, 1, 0, &q);
    t.ponta = 0;
    quadro(&t, 1, 1, 0, &q);
    CHECA(cliques == 1, "toque = clic (%d)", cliques);
    painel_saida_t s;
    agora += 400;
    painel_gestos_tique(&ges, agora, &s);
    saida(&s);
    CHECA(!(botoes & PNL_ESQ), "y se suelta solo");
    /* dos dedos hacia abajo: rueda */
    agora += 500;
    zerar();
    for (int i = 0; i < 25; i++) {
        dedo_t d2[2] = { { 1, 1, 2, 1200, 600 + i * 20 }, { 1, 1, 3, 1600, 620 + i * 20 } };
        quadro(d2, 2, 2, 0, &q);
    }
    CHECA(q.dedos == 2 && q.tem2 && q.x == 1200, "dos dedos, el primario es el de antes (%d, %d)", q.dedos, q.x);
    dedo_t d0[2] = { { 1, 0, 2, 1200, 1100 }, { 1, 0, 3, 1600, 1120 } };
    quadro(d0, 2, 2, 0, &q);
    CHECA(tot_rv >= 3 && tot_dx == 0 && tot_dy == 0 && cliques == 0, "dos dedos abajo = rueda (%d muescas, mov %d,%d)", tot_rv, tot_dx, tot_dy);
    /* palma: sin confianza no mueve */
    agora += 500;
    zerar();
    for (int i = 0; i < 10; i++) {
        dedo_t p = { 0, 1, 4, 500 + i * 50, 500 };
        quadro(&p, 1, 1, 0, &q);
    }
    CHECA(tot_dx == 0 && q.largura == 1, "la palma (sin confianza) no mueve");
    dedo_t pa = { 0, 0, 4, 1000, 500 };
    quadro(&pa, 1, 1, 0, &q);
    /* hybrid: 3 contactos en dos informes (2 + 1, el segundo con contactos = 0) */
    agora += 500;
    dedo_t h1[2] = { { 1, 1, 0, 100, 100 }, { 1, 1, 1, 200, 200 } };
    dedo_t h2[1] = { { 1, 1, 2, 300, 300 } };
    CHECA(quadro(h1, 2, 3, 0, &q) == 0, "hybrid: el primer informe no completa el cuadro");
    CHECA(quadro(h2, 1, 0, 0, &q) == 1 && q.dedos == 3, "hybrid: el segundo completa 3 dedos (%d)", q.dedos);
    dedo_t hz[2] = { { 1, 0, 0, 100, 100 }, { 1, 0, 1, 200, 200 } };
    quadro(hz, 2, 3, 0, &q);
    dedo_t hz2[1] = { { 1, 0, 2, 300, 300 } };
    quadro(hz2, 1, 0, 0, &q);
    CHECA(q.dedos == 0, "hybrid: todos arriba");
    /* clickpad: pulsar en la esquina inferior derecha = botón derecho; en el centro, izquierdo */
    agora += 500;
    dedo_t esq = { 1, 1, 0, 2800, 1800 };
    quadro(&esq, 1, 1, 1, &q);
    CHECA(q.botoes == PNL_DIR, "clic en la esquina inferior derecha = derecho (%u)", q.botoes);
    esq.x = 2000;   /* se mueve con el botón pulsado: sigue siendo el derecho */
    quadro(&esq, 1, 1, 1, &q);
    CHECA(q.botoes == PNL_DIR, "mientras se mantiene, el mismo botón");
    quadro(&esq, 1, 1, 0, &q);
    CHECA(q.botoes == 0, "al soltar, ninguno");
    esq.x = 1500; esq.y = 900;
    quadro(&esq, 1, 1, 1, &q);
    CHECA(q.botoes == PNL_ESQ, "clic en el centro = izquierdo");
    quadro(&esq, 1, 1, 0, &q);
    dedo_t dd[2] = { { 1, 1, 0, 1000, 900 }, { 1, 1, 1, 1400, 900 } };
    quadro(dd, 2, 2, 1, &q);
    CHECA(q.botoes == PNL_DIR, "clic con dos dedos = derecho");
    quadro(dd, 2, 2, 0, &q);
    /* D624: el índice descansa arriba y el pulgar pulsa abajo a la izquierda: izquierdo (no «dos dedos») */
    dedo_t pg[2] = { { 1, 1, 0, 1800, 600 }, { 1, 1, 1, 600, 1800 } };
    quadro(pg, 2, 2, 1, &q);
    CHECA(q.botoes == PNL_ESQ, "pulgar abajo a la izquierda con el índice apoyado = izquierdo (%u)", q.botoes);
    quadro(pg, 2, 2, 0, &q);
    pg[1].x = 2800;
    quadro(pg, 2, 2, 1, &q);
    CHECA(q.botoes == PNL_DIR, "pulgar abajo a la derecha con el índice apoyado = derecho (%u)", q.botoes);
    quadro(pg, 2, 2, 0, &q);
    /* informe con contactos absurdos */
    uint8_t b[20];
    int n = informe_ptp(b, dd, 2, 0, 200, 0);
    CHECA(ihid_ptp_decodificar(&ptp, &est, b + 1, n - 1, &q) == -1, "200 contactos: inválido");
    /* ratón */
    uint8_t r[4] = { 0x01, (uint8_t)-5, 7, 1 };
    int dx, dy, rv, rh;
    uint8_t bt;
    ihid_rato_decodificar(&rato, r, 4, &dx, &dy, &rv, &rh, &bt);
    CHECA(dx == -5 && dy == 7 && rv == -1 && rh == 0 && bt == PNL_ESQ, "ratón: %d %d rueda %d botón %u", dx, dy, rv, bt);
}

int main(void)
{
    prova_tempos();
    prova_transferencias();
    prova_ordens();
    prova_descritor();
    prova_informes();
    if (falhas) { printf("%d de %d comprobaciones fallan\n", falhas, checagens); return 1; }
    printf("todo bien (%d comprobaciones)\n", checagens);
    return 0;
}
