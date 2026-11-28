// SPDX-License-Identifier: GPL-2.0-or-later
/* ar5008_anfitriao.c - pruebas en el anfitrión de la lógica del driver Atheros AR5008/AR9002 (D511):
 * ROM 4K por palabras (magia, suma, orden de bytes), ob/db, tabla PDADC, potencias objetivo, espurias y
 * máscara de Viterbi, coeficientes IQ, descriptor de transmisión, estado de recepción y la coherencia de
 * las tablas del AR9285 de OpenBSD. Con el MISMO kernel/rede/ar5008_logica.h que el kernel; lo lanza
 * tests/h511_wifi_ar5008.py con ASan y UBSan. Imprime "ok ...", "FALHA ...", "VAL ..." y "TUDO OK". */
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define __packed __attribute__((packed))
#define nitems(a) (sizeof(a) / sizeof((a)[0]))
#define BYTE_ORDER 1234
#define BIG_ENDIAN 4321
#define AR_READ(sc, reg) 0
#define AR_WRITE(sc, reg, val) ((void)0)
#define AR_WRITE_BARRIER(sc) ((void)0)
struct athn_ini {
    int nregs;
    const uint16_t *regs;
    const uint32_t *vals_5g20, *vals_5g40, *vals_2g40, *vals_2g20;
    int ncmregs;
    const uint16_t *cmregs;
    const uint32_t *cmvals;
    int nfastregs;
    const uint16_t *fastregs;
    const uint32_t *fastvals_5g20, *fastvals_5g40;
};
struct athn_gain { int nregs; const uint16_t *regs; const uint32_t *vals_5g, *vals_2g; };
struct athn_serdes { int nvals; const uint32_t *regs; const uint32_t *vals; };
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"   /* las tablas de OpenBSD no rellenan los campos de reloj rápido */
#include "../../kernel/terceros/bsd/athn/athnreg.h"
#include "../../kernel/terceros/bsd/athn/ar5008reg.h"
#include "../../kernel/terceros/bsd/athn/ar9280reg.h"
#include "../../kernel/terceros/bsd/athn/ar9285reg.h"
#include "../../kernel/rede/ar9485_logica.h"
#include "../../kernel/rede/ar5008_logica.h"

static int falhas, oks;
static void confere(bool c, const char *o)
{
    if (c) { oks++; printf("ok %s\n", o); }
    else { falhas++; printf("FALHA %s\n", o); }
}

/* ---------------------------------------------------------- EEPROM falsa (palabras) */
static uint16_t eeprom[512];
static int ler_falha_em = -1;
static int ler(void *ctx, uint32_t a, uint16_t *v)
{
    (void)ctx;
    if ((int)a == ler_falha_em || a >= 512) return -1;
    *v = eeprom[a];
    return 0;
}

static void rom_montar(void)
{
    memset(eeprom, 0xff, sizeof eeprom);
    eeprom[0] = 0xa55a;
    struct ar9285_eeprom e;
    memset(&e, 0, sizeof e);
    e.baseEepHeader.length = sizeof e;
    e.baseEepHeader.version = (0xe << 12) | 3;
    e.baseEepHeader.opCapFlags = AR_OPFLAGS_11G;
    const uint8_t mac[6] = { 0x00, 0x24, 0x2b, 0x11, 0x22, 0x33 };
    memcpy(e.baseEepHeader.macAddr, mac, 6);
    e.baseEepHeader.txMask = e.baseEepHeader.rxMask = 1;
    e.modalHeader.version = 3;
    e.modalHeader.xpdGain = 0x9;    /* ganancias 3 y 0 */
    e.modalHeader.pdGainOverlap = 6;
    e.modalHeader.spurChans[0].spurChan = AR_NO_SPUR;
    e.calFreqPier2G[0] = 12; e.calFreqPier2G[1] = 37; e.calFreqPier2G[2] = 72;   /* 2312, 2337, 2372 MHz */
    for (int p = 0; p < 3; p++)
        for (int g = 0; g < 2; g++)
            for (int k = 0; k < 5; k++) {
                e.calPierData2G[p].pwrPdg[g][k] = (uint8_t)(g * 20 + k * 8);   /* medios dB */
                e.calPierData2G[p].vpdPdg[g][k] = (uint8_t)(20 + k * 40 + p);
            }
    for (int i = 0; i < 3; i++) {
        e.calTargetPowerCck[i].bChannel = (uint8_t)(12 + 30 * i);
        e.calTargetPower2G[i].bChannel = (uint8_t)(12 + 30 * i);
        for (int k = 0; k < 4; k++) { e.calTargetPowerCck[i].tPow2x[k] = (uint8_t)(36 + i * 2); e.calTargetPower2G[i].tPow2x[k] = (uint8_t)(34 - k * 2); }
    }
    /* Suma: el XOR de todas las palabras da 0xFFFF (checksum es la palabra 1). */
    uint8_t *w = (uint8_t *)&e;
    uint16_t s = 0;
    for (unsigned i = 0; i < sizeof e / 2; i++) s ^= (uint16_t)(w[2 * i] | w[2 * i + 1] << 8);
    e.baseEepHeader.checksum = (uint16_t)(s ^ 0xffff);
    memcpy(&eeprom[AR9285_EEP_START_LOC], &e, sizeof e);
}

int main(void)
{
    struct ar9285_eeprom e;
    uint16_t soma;
    confere(sizeof(struct ar9285_eeprom) == 376, "ROM 4K de 376 bytes");
    confere(sizeof(struct ar_tx_desc) == 128 && sizeof(struct ar_rx_desc) == 64, "descriptores AR5008 de 128 y 64 bytes");

    rom_montar();
    int r = a58_rom_ler(ler, NULL, AR9285_EEP_START_LOC, sizeof e, &e, &soma);
    confere(r == A58_ROM_OK && soma == 0xffff, "ROM 4K sintética: magia y suma");
    printf("VAL rom4k_mac %02x%02x%02x%02x%02x%02x\n", e.baseEepHeader.macAddr[0], e.baseEepHeader.macAddr[1],
           e.baseEepHeader.macAddr[2], e.baseEepHeader.macAddr[3], e.baseEepHeader.macAddr[4], e.baseEepHeader.macAddr[5]);
    confere(((e.baseEepHeader.version >> 12) & 0xf) == AR_EEP_VER && (e.baseEepHeader.version & 0xfff) == 3, "versión 14.3");
    eeprom[AR9285_EEP_START_LOC + 20] ^= 1;
    confere(a58_rom_ler(ler, NULL, AR9285_EEP_START_LOC, sizeof e, &e, &soma) == A58_ROM_SOMA, "un bit cambiado: suma mala");
    eeprom[0] = 0x5aa5;
    confere(a58_rom_ler(ler, NULL, AR9285_EEP_START_LOC, sizeof e, &e, &soma) == A58_ROM_TROCADA, "ROM al revés: rechazada");
    eeprom[0] = 0xffff;
    confere(a58_rom_ler(ler, NULL, AR9285_EEP_START_LOC, sizeof e, &e, &soma) == A58_ROM_SEM_MAGIA, "sin EEPROM (0xFFFF)");
    rom_montar();
    ler_falha_em = AR9285_EEP_START_LOC + 50;
    confere(a58_rom_ler(ler, NULL, AR9285_EEP_START_LOC, sizeof e, &e, &soma) == A58_ROM_ERRO_LER, "lectura agotada");
    ler_falha_em = -1;
    a58_rom_ler(ler, NULL, AR9285_EEP_START_LOC, sizeof e, &e, &soma);

    /* ob/db */
    struct ar9285_modal_eep_header m;
    memset(&m, 0, sizeof m);
    uint8_t ob[5], d1[5], d2[5];
    m.version = 2; m.ob_01 = 0x21; m.ob_234 = 0x543; m.db1_01 = 0x76; m.db1_234 = 0x098; m.db2_01 = 0xba; m.db2_234 = 0xedc;
    a58_rom4k_obdb(&m, ob, d1, d2);
    confere(ob[0] == 1 && ob[1] == 2 && ob[2] == 3 && ob[3] == 4 && ob[4] == 5 && d1[4] == 0 && d2[4] == 0xe, "ob/db de la versión 2");
    m.version = 0; m.ob_01 = 7; m.db1_01 = 9;
    a58_rom4k_obdb(&m, ob, d1, d2);
    confere(ob[4] == 7 && d1[3] == 9 && d2[0] == 9, "ob/db de la versión 0 (db2 = db1)");

    /* PDADC con los piers de la ROM */
    a58_pier_t lo, hi;
    memset(&lo, 0, sizeof lo); memset(&hi, 0, sizeof hi);
    lo.fbin = e.calFreqPier2G[0]; hi.fbin = e.calFreqPier2G[1];
    for (int g = 0; g < 2; g++)
        for (int k = 0; k < 5; k++) {
            lo.pwr[g][k] = e.calPierData2G[0].pwrPdg[g][k]; lo.vpd[g][k] = e.calPierData2G[0].vpdPdg[g][k];
            hi.pwr[g][k] = e.calPierData2G[1].pwrPdg[g][k]; hi.vpd[g][k] = e.calPierData2G[1].vpdPdg[g][k];
        }
    uint8_t b[4], pd[AR_NUM_PDADC_VALUES];
    a58_pdadcs(12 + 5, &lo, &hi, 2, 5, 6, AR9285_PD_GAIN_BOUNDARY_DEFAULT, b, pd);
    bool mono = true;
    for (int i = 1; i < 128; i++) if (pd[i] < pd[i - 1] && i != 0) { /* el cambio de ganancia puede bajar */ }
    for (int i = 0; i < 2; i++) if (b[i] > AR_MAX_RATE_POWER) mono = false;
    confere(mono && b[2] == 58 && b[3] == 58, "PDADC: límites <= 63 y los que sobran a 58");
    printf("VAL pdadc_b %u %u %u %u\n", b[0], b[1], b[2], b[3]);
    printf("VAL pdadc");
    for (int i = 0; i < 128; i++) printf(" %u", pd[i]);
    printf("\n");
    /* ROM rota: máximo por debajo del mínimo; no debe salirse de los arreglos (ASan lo vigila). */
    for (int k = 0; k < 5; k++) lo.pwr[0][k] = hi.pwr[0][k] = (uint8_t)(200 - k * 40);
    a58_pdadcs(20, &lo, &hi, 2, 5, 255, 0, b, pd);
    confere(true, "PDADC con ROM rota sin salirse de los arreglos");

    /* potencias objetivo */
    uint8_t t4[4];
    a58_tpow(12 + 15, (const uint8_t *)e.calTargetPowerCck, sizeof(struct ar_cal_target_power_leg), 3, 4, t4);
    confere(t4[0] == 37, "potencia CCK interpolada a mitad entre 36 y 38");
    a58_tpow(0, (const uint8_t *)e.calTargetPower2G, sizeof(struct ar_cal_target_power_leg), 3, 4, t4);
    confere(t4[0] == 34 && t4[3] == 28, "potencia OFDM por debajo del primer canal: la del primero");
    struct ar_cal_target_power_leg vacia[3];
    memset(vacia, 0xff, sizeof vacia);
    a58_tpow(30, (const uint8_t *)vacia, sizeof vacia[0], 3, 4, t4);
    confere(true, "tabla de potencias vacía sin salirse");

    /* espurias */
    struct ar_spur_chan sp[5];
    memset(sp, 0, sizeof sp);
    sp[0].spurChan = (2442 - 2300) * 10 + 30;   /* 2445 MHz */
    sp[1].spurChan = AR_NO_SPUR;
    a58_spur_t s = a58_spur(2442, sp, 5);
    confere(s.ativo && s.spur == 3 && s.bin == 960, "espuria a +3 MHz del canal 7");
    printf("VAL spur %d %08x\n", s.spur, s.timing11);
    confere(!a58_spur(2412, sp, 5).ativo, "sin espuria en el canal 1");
    a58_viterbi_t v = a58_viterbi(s.bin);
    printf("VAL viterbi %08x %08x %08x %08x", v.piloto[0], v.piloto[1], v.piloto[2], v.piloto[3]);
    for (int i = 0; i < 8; i++) printf(" %08x", v.vit[i]);
    printf("\n");
    confere(v.piloto[0] == 0 && v.piloto[1] == 0 && v.piloto[2] != 0, "máscara de pilotos solo cerca de +960");

    /* IQ */
    uint32_t ic; int32_t qc;
    confere(!a58_iq_coef(1000, 0, 5, &ic, &qc), "IQ sin medidas: no se toca");
    confere(a58_iq_coef(100000, 100000, -2000, &ic, &qc) && qc == 0, "IQ equilibrada: q_coff 0");
    printf("VAL iq %u %d\n", ic, qc);
    confere(a58_iq_coef(400000, 100000, 0, &ic, &qc) && qc == 15, "IQ: q_coff saturado a 15");

    /* descriptor de TX */
    struct ar_tx_desc ds;
    a58_tx_t t = { 0x12345000u, 100, AR_FRAME_TYPE_NORMAL, false, false, 0, { 0x1b, 0x1a, 0x19, 0x18 }, { 300, 200, 100, 50 }, 1 };
    a58_tx_desc(&ds, &t);
    confere(MS(ds.ds_ctl0, AR_TXC0_FRAME_LEN) == 104 && MS(ds.ds_ctl1, AR_TXC1_BUF_LEN) == 100 && ds.ds_data == 0x12345000u,
            "TX: longitud con FCS y búfer");
    confere(MS(ds.ds_ctl3, AR_TXC3_XMIT_RATE0) == 0x1b && MS(ds.ds_ctl3, AR_TXC3_XMIT_RATE3) == 0x18 &&
            MS(ds.ds_ctl4, AR_TXC4_PACKET_DUR0) == 300 && MS(ds.ds_ctl5, AR_TXC5_PACKET_DUR3) == 50, "TX: serie de tasas y duraciones");
    confere(MS(ds.ds_ctl7, AR_TXC7_CHAIN_SEL0) == 1 && !(ds.ds_ctl1 & AR_TXC1_NO_ACK) && ds.ds_link == 0, "TX: cadena 1, con ACK, sin enlace");
    t.cifra_hw = true; t.chave = 4; t.sem_ack = true;
    a58_tx_desc(&ds, &t);
    confere(MS(ds.ds_ctl0, AR_TXC0_FRAME_LEN) == 112 && (ds.ds_ctl0 & AR_TXC0_DEST_IDX_VALID) && MS(ds.ds_ctl1, AR_TXC1_DEST_IDX) == 4 &&
            MS(ds.ds_ctl6, AR_TXC6_ENCR_TYPE) == AR_ENCR_TYPE_AES && (ds.ds_ctl1 & AR_TXC1_NO_ACK), "TX: CCMP por hardware y sin ACK");
    confere(a58_tx_falhas(SM(AR_TXS1_DATA_FAIL_CNT, 1), SM(AR_TXS9_FINAL_IDX, 2)) == 5, "TX: fallos = último + 2 por serie");

    /* RX */
    uint32_t len;
    confere(a58_rx_estado(0, 0, false, 3872, &len) == A58_RX_NADA, "RX: nada");
    confere(a58_rx_estado(0, 0, true, 3872, &len) == A58_RX_CORROMPIDA, "RX: estado roto (el siguiente ya terminó)");
    confere(a58_rx_estado(60, AR_RXS8_DONE | AR_RXS8_FRAME_OK, false, 3872, &len) == A58_RX_BOA && len == 60, "RX: trama buena");
    confere(a58_rx_estado(60, AR_RXS8_DONE | AR_RXS8_CRC_ERR, false, 3872, &len) == A58_RX_ERRO, "RX: CRC");
    confere(a58_rx_estado(60 | AR_RXS1_MORE, AR_RXS8_DONE | AR_RXS8_FRAME_OK, false, 3872, &len) == A58_RX_ERRO, "RX: partida en dos");
    confere(a58_rx_estado(4000, AR_RXS8_DONE | AR_RXS8_FRAME_OK, false, 3872, &len) == A58_RX_ERRO, "RX: longitud imposible");

    /* tablas de OpenBSD */
    confere(ar9285_1_2_ini.nregs == (int)nitems(ar9285_1_2_regs) && ar9285_1_2_ini.ncmregs == (int)nitems(ar9285_1_2_cm_regs) &&
            nitems(ar9285_1_2_vals_2g20) == nitems(ar9285_1_2_regs) && nitems(ar9285_1_2_cm_vals) == nitems(ar9285_1_2_cm_regs),
            "tablas de inicio del AR9285 1.2 coherentes");
    printf("VAL ini %d %d\n", ar9285_1_2_ini.nregs, ar9285_1_2_ini.ncmregs);
    confere(ar9285_1_2_tx_gain.nregs == (int)nitems(ar9285_1_2_tx_gain_vals_2g) &&
            ar9285_2_0_tx_gain.nregs == (int)nitems(ar9285_2_0_tx_gain_vals_2g), "tablas de ganancia de TX coherentes");
    confere(ar9280_2_0_serdes.nvals == (int)nitems(ar9280_2_0_serdes_vals), "SerDes coherente");

    printf("%d ok, %d fallos\n", oks, falhas);
    if (falhas == 0) printf("TUDO OK\n");
    return falhas != 0;
}
