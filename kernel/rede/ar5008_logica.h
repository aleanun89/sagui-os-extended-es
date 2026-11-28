// SPDX-License-Identifier: GPL-2.0-or-later
/* ar5008_logica.h - la parte pura del driver de las Atheros AR5008/AR9002 PCIe (D511):
 * lectura de la ROM por palabras (magia, suma), campos ob/db de la ROM «4K»
 * del AR9285, tabla PDADC del control de potencia en lazo cerrado, potencias objetivo por
 * tasa, máscara de Viterbi de la mitigación de espurias, coeficientes de la calibración IQ y
 * el descriptor de transmisión de 128 bytes. Sin acceso al hardware: lo compilan igual el
 * kernel (kernel/rede/ar5008.c) y la prueba del anfitrión (tests/recursos/ar5008_anfitriao.c,
 * tests/h511_wifi_ar5008.py).
 *
 * Escrito leyendo el athn(4) de OpenBSD (ISC): ar5008.c, ar9280.c, ar9285.c y athn.c. Antes de
 * incluirlo hay que incluir athnreg.h, ar5008reg.h y ar9285reg.h (kernel/terceros/bsd/athn/),
 * que dan las estructuras de la ROM y de los descriptores, y ar9485_logica.h (interpolación,
 * tasas y tiempos de trama, comunes a toda la familia ath9k). */
#ifndef SAGUI_AR5008_LOGICA_H
#define SAGUI_AR5008_LOGICA_H

#define A58_MIN(a, b) ((a) < (b) ? (a) : (b))
#define A58_MAX(a, b) ((a) > (b) ? (a) : (b))
#define A58_ABS(a)    ((a) < 0 ? -(a) : (a))

/* ---------------------------------------------------------- ROM por palabras (ar5008_read_rom) */

typedef int (*a58_ler_palavra_t)(void *ctx, uint32_t endereco, uint16_t *valor);

#define A58_ROM_OK          0
#define A58_ROM_SEM_MAGIA  -1   /* la palabra 0 no es 0xA55A (ni al revés): no hay ROM o no se lee */
#define A58_ROM_ERRO_LER   -2   /* el controlador de la EEPROM no contestó */
#define A58_ROM_SOMA       -3   /* la suma de control no da 0xFFFF */

#define A58_ROM_TROCADA    -4   /* ROM en el otro orden de bytes (placas big endian): no se soporta */

/* Lee «nbytes» de ROM a partir de la palabra «base» en «dst» (orden del anfitrión). Las ROM en el otro orden
 * (magia 0x5AA5, de placas big endian) no se aceptan: athn las da la vuelta campo a campo y en un portátil PC
 * no aparecen; mejor parar que programar la radio con valores mal leídos. */
static inline int a58_rom_ler(a58_ler_palavra_t ler, void *ctx, uint32_t base, int nbytes, void *dst_v,
                              uint16_t *soma_lida)
{
    uint8_t *dst = (uint8_t *)dst_v;   /* la estructura de la ROM es «packed»: se escribe byte a byte */
    uint16_t magia, soma = 0, w;
    if (ler(ctx, 0, &magia) != 0) return A58_ROM_ERRO_LER;
    if (magia == 0x5aa5) return A58_ROM_TROCADA;
    if (magia != 0xa55a) return A58_ROM_SEM_MAGIA;
    int n = nbytes / 2;
    for (int i = 0; i < n; i++) {
        if (ler(ctx, base + (uint32_t)i, &w) != 0) return A58_ROM_ERRO_LER;
        dst[2 * i] = (uint8_t)w;
        dst[2 * i + 1] = (uint8_t)(w >> 8);
        soma ^= w;
    }
    if (soma_lida) *soma_lida = soma;
    return soma == 0xffff ? A58_ROM_OK : A58_ROM_SOMA;
}

/* ---------------------------------------------------------- ROM 4K: ob/db (ar9285_init_from_rom) */

static inline void a58_rom4k_obdb(const struct ar9285_modal_eep_header *m, uint8_t ob[5], uint8_t db1[5], uint8_t db2[5])
{
    if (m->version >= 2) {
        ob[0] = (m->ob_01 >> 0) & 0xf;   ob[1] = (m->ob_01 >> 4) & 0xf;
        ob[2] = (m->ob_234 >> 0) & 0xf;  ob[3] = (m->ob_234 >> 4) & 0xf;  ob[4] = (m->ob_234 >> 8) & 0xf;
        db1[0] = (m->db1_01 >> 0) & 0xf; db1[1] = (m->db1_01 >> 4) & 0xf;
        db1[2] = (m->db1_234 >> 0) & 0xf; db1[3] = (m->db1_234 >> 4) & 0xf; db1[4] = (m->db1_234 >> 8) & 0xf;
        db2[0] = (m->db2_01 >> 0) & 0xf; db2[1] = (m->db2_01 >> 4) & 0xf;
        db2[2] = (m->db2_234 >> 0) & 0xf; db2[3] = (m->db2_234 >> 4) & 0xf; db2[4] = (m->db2_234 >> 8) & 0xf;
    } else if (m->version == 1) {
        ob[0] = (m->ob_01 >> 0) & 0xf;   ob[1] = (m->ob_01 >> 4) & 0xf;
        ob[2] = ob[3] = ob[4] = ob[1];
        db1[0] = (m->db1_01 >> 0) & 0xf; db1[1] = (m->db1_01 >> 4) & 0xf;
        db1[2] = db1[3] = db1[4] = db1[1];
        db2[0] = (m->db2_01 >> 0) & 0xf; db2[1] = (m->db2_01 >> 4) & 0xf;
        db2[2] = db2[3] = db2[4] = db2[1];
    } else {
        ob[0] = m->ob_01;
        ob[1] = ob[2] = ob[3] = ob[4] = ob[0];
        db1[0] = m->db1_01;
        db1[1] = db1[2] = db1[3] = db1[4] = db1[0];
        db2[0] = m->db1_01;   /* db2_01 no existe en la versión 0 */
        db2[1] = db2[2] = db2[3] = db2[4] = db2[0];
    }
}

/* ---------------------------------------------------------- control de potencia (ar5008_get_pdadcs) */

#define A58_ICEPTS_MAX 5

typedef struct {
    uint8_t fbin;
    uint8_t pwr[AR_PD_GAINS_IN_MASK][A58_ICEPTS_MAX];
    uint8_t vpd[AR_PD_GAINS_IN_MASK][A58_ICEPTS_MAX];
} a58_pier_t;

static inline uint8_t a58_vpd(uint8_t pwr, const uint8_t *pwrPdg, const uint8_t *vpdPdg, int nicepts)
{
    int i, lo, hi;
    for (i = 0; i < nicepts; i++)
        if (pwrPdg[i] > pwr) break;
    hi = i;
    lo = hi - 1;
    if (lo == -1) lo = hi;
    else if (hi == nicepts) hi = lo;
    return (uint8_t)ar9485_interpolar(pwr, pwrPdg[lo], vpdPdg[lo], pwrPdg[hi], vpdPdg[hi]);
}

/* La tabla de 128 PDADC y los 4 límites entre ganancias (ar5008_get_pdadcs para la familia AR9280 en adelante,
 * que es la que se soporta aquí: el arreglo del AR5416 1.0 no hace falta). «boundary_resto» es el valor de los
 * límites que sobran (AR9285: AR9285_PD_GAIN_BOUNDARY_DEFAULT; si es 0, el último calculado). */
static inline void a58_pdadcs(uint8_t fbin, const a58_pier_t *lop, const a58_pier_t *hip, int nxpdgains, int nicepts,
                              uint8_t overlap, uint8_t boundary_resto, uint8_t *boundaries, uint8_t *pdadcs)
{
#define DB(x) ((x) / 2)
    uint8_t minpwr[AR_PD_GAINS_IN_MASK], maxpwr[AR_PD_GAINS_IN_MASK];
    uint8_t vpd[AR_MAX_PWR_RANGE_IN_HALF_DB], pwr;
    int16_t ss, vpdstep, val;
    int i, j, npdadcs, nvpds, maxidx, tgtidx;
    if (nxpdgains < 1) nxpdgains = 1;
    if (nxpdgains > AR_PD_GAINS_IN_MASK) nxpdgains = AR_PD_GAINS_IN_MASK;
    if (nicepts > A58_ICEPTS_MAX) nicepts = A58_ICEPTS_MAX;
    for (i = 0; i < nxpdgains; i++) {
        minpwr[i] = A58_MAX(lop->pwr[i][0], hip->pwr[i][0]);
        maxpwr[i] = A58_MIN(lop->pwr[i][nicepts - 1], hip->pwr[i][nicepts - 1]);
    }
    npdadcs = 0;
    for (i = 0; i < nxpdgains; i++) {
        if (i != nxpdgains - 1) boundaries[i] = (uint8_t)(DB(maxpwr[i] + minpwr[i + 1]) / 2);
        else boundaries[i] = (uint8_t)DB(maxpwr[i]);
        if (boundaries[i] > AR_MAX_RATE_POWER) boundaries[i] = AR_MAX_RATE_POWER;
        if (i != 0) ss = (int16_t)(boundaries[i - 1] - DB(minpwr[i]) - overlap + 1);
        else ss = (int16_t)-DB(minpwr[i]);
        /* Una ROM rota (máximo por debajo del mínimo) no debe salirse de vpd[]. */
        nvpds = maxpwr[i] >= minpwr[i] ? DB(maxpwr[i] - minpwr[i]) + 1 : 1;
        if (nvpds > AR_MAX_PWR_RANGE_IN_HALF_DB) nvpds = AR_MAX_PWR_RANGE_IN_HALF_DB;
        for (j = 0; j < AR_MAX_PWR_RANGE_IN_HALF_DB; j++) vpd[j] = 0;
        pwr = minpwr[i];
        for (j = 0; j < nvpds; j++) {
            uint8_t lovpd = a58_vpd(pwr, lop->pwr[i], lop->vpd[i], nicepts);
            uint8_t hivpd = a58_vpd(pwr, hip->pwr[i], hip->vpd[i], nicepts);
            vpd[j] = (uint8_t)ar9485_interpolar(fbin, lop->fbin, lovpd, hip->fbin, hivpd);
            pwr = (uint8_t)(pwr + 2);
        }
        vpdstep = vpd[1] > vpd[0] ? (int16_t)(vpd[1] - vpd[0]) : 1;
        while (ss < 0 && npdadcs < AR_NUM_PDADC_VALUES - 1) {
            val = (int16_t)(vpd[0] + ss * vpdstep);
            pdadcs[npdadcs++] = (uint8_t)A58_MAX(val, 0);
            ss++;
        }
        tgtidx = boundaries[i] + overlap - DB(minpwr[i]);
        maxidx = A58_MIN(tgtidx, nvpds);
        while (ss < maxidx && npdadcs < AR_NUM_PDADC_VALUES - 1) pdadcs[npdadcs++] = vpd[ss++];
        if (tgtidx < maxidx) continue;
        if (nvpds >= 2 && vpd[nvpds - 1] > vpd[nvpds - 2]) vpdstep = (int16_t)(vpd[nvpds - 1] - vpd[nvpds - 2]);
        else vpdstep = 1;
        while (ss <= tgtidx && npdadcs < AR_NUM_PDADC_VALUES - 1) {
            val = (int16_t)(vpd[nvpds - 1] + (ss - maxidx + 1) * vpdstep);
            pdadcs[npdadcs++] = (uint8_t)A58_MIN(val, 255);
            ss++;
        }
    }
    uint8_t b = boundary_resto ? boundary_resto : boundaries[nxpdgains - 1];
    for (i = nxpdgains; i < AR_PD_GAINS_IN_MASK; i++) boundaries[i] = b;
    if (npdadcs == 0) pdadcs[npdadcs++] = 0;
    for (; npdadcs < AR_NUM_PDADC_VALUES; npdadcs++) pdadcs[npdadcs] = pdadcs[npdadcs - 1];
#undef DB
}

/* Potencias objetivo (ar5008_get_lg_tpow / ar5008_get_ht_tpow): interpolación entre las dos entradas de la
 * tabla que rodean a fbin; «paso» es el tamaño de cada entrada (5 o 9 bytes: canal y potencias). */
static inline void a58_tpow(uint8_t fbin, const uint8_t *tabla, int paso, int nchans, int npot, uint8_t *tpow)
{
    int i, lo, hi;
    for (i = 0; i < nchans; i++)
        if (tabla[i * paso] == AR_BCHAN_UNUSED || tabla[i * paso] > fbin) break;
    hi = i;
    lo = hi - 1;
    if (lo == -1) lo = hi;
    else if (hi == nchans || tabla[hi * paso] == AR_BCHAN_UNUSED) hi = lo;
    if (lo >= nchans) lo = hi = nchans - 1;   /* tabla sin ninguna entrada útil */
    for (i = 0; i < npot; i++)
        tpow[i] = (uint8_t)ar9485_interpolar(fbin, tabla[lo * paso], tabla[lo * paso + 1 + i], tabla[hi * paso],
                                             tabla[hi * paso + 1 + i]);
}

/* ---------------------------------------------------------- espurias (ar9280_spur_mitigate y ar5008_set_viterbi_mask) */

typedef struct {
    bool     ativo;
    int      spur;                      /* MHz desde el centro del canal */
    uint32_t timing11, sfcorr_ext;      /* AR_PHY_TIMING11 y AR_PHY_SFCORR_EXT */
    int      bin;
} a58_spur_t;

/* Busca en la tabla de la ROM una espuria a menos de 10 MHz del canal (HT20) y calcula sus registros. */
static inline a58_spur_t a58_spur(uint16_t freq, const struct ar_spur_chan *sc_tab, int n)
{
    a58_spur_t r = { false, 0, 0, 0, 0 };
    int i, spur = 0;
    for (i = 0; i < n; i++) {
        spur = sc_tab[i].spurChan;
        if (spur == AR_NO_SPUR) return r;
        spur = spur / 10 + AR_BASE_FREQ_2GHZ - freq;
        if (A58_ABS(spur) < 10) break;
    }
    if (i == n) return r;
    r.ativo = true;
    r.spur = spur;
    int spur_delta_phase = (spur * 524288) / 10;
    int spur_freq_sd = (spur * 2048) / 44;
    r.timing11 = AR_PHY_TIMING11_USE_SPUR_IN_AGC | SM(AR_PHY_TIMING11_SPUR_FREQ_SD, (uint32_t)spur_freq_sd) |
                 SM(AR_PHY_TIMING11_SPUR_DELTA_PHASE, (uint32_t)spur_delta_phase);
    r.sfcorr_ext = SM(AR_PHY_SFCORR_SPUR_SUBCHNL_SD, 0);
    r.bin = spur * 320;
    return r;
}

/* Las 4 máscaras de pilotos y las 8 de Viterbi de una espuria en «bin» (en centésimas de subportadora). El
 * orden de bits (y los dos índices raros que athn marca con XXX) se respetan tal cual. */
typedef struct { uint32_t piloto[4]; uint32_t vit[8]; } a58_viterbi_t;

static inline a58_viterbi_t a58_viterbi(int bin)
{
    a58_viterbi_t o;
    uint8_t m[62], p[62];
    int i, bit, cur = -6000;
    for (i = 0; i < 4; i++) {
        o.piloto[i] = 0;
        for (bit = 0; bit < 30; bit++) {
            if (A58_ABS(cur - bin) < 100) o.piloto[i] |= 1u << bit;
            cur += 100;
        }
        if (cur == 0) cur = 100;
    }
    for (i = 0; i < 62; i++) m[i] = p[i] = 0;
    for (cur = 6100; cur >= 0; cur -= 100) p[cur / 100] = A58_ABS(cur - bin) < 75;
    for (cur = -100; cur >= -6100; cur -= 100) m[-cur / 100] = A58_ABS(cur - bin) < 75;
#define B(a, s) ((uint32_t)(a) << (s))
    o.vit[0] = B(m[46], 30) | B(m[47], 28) | B(m[48], 26) | B(m[49], 24) | B(m[50], 22) | B(m[51], 20) | B(m[52], 18) |
               B(m[53], 16) | B(m[54], 14) | B(m[55], 12) | B(m[56], 10) | B(m[57], 8) | B(m[58], 6) | B(m[59], 4) |
               B(m[60], 2) | B(m[61], 0);
    o.vit[1] = B(m[31], 28) | B(m[32], 26) | B(m[33], 24) | B(m[34], 22) | B(m[35], 20) | B(m[36], 18) | B(m[37], 16) |
               B(m[48], 14) | B(m[39], 12) | B(m[40], 10) | B(m[41], 8) | B(m[42], 6) | B(m[43], 4) | B(m[44], 2) |
               B(m[45], 0);
    o.vit[2] = B(m[16], 30) | B(m[16], 28) | B(m[18], 26) | B(m[18], 24) | B(m[20], 22) | B(m[20], 20) | B(m[22], 18) |
               B(m[22], 16) | B(m[24], 14) | B(m[24], 12) | B(m[25], 10) | B(m[26], 8) | B(m[27], 6) | B(m[28], 4) |
               B(m[29], 2) | B(m[30], 0);
    o.vit[3] = B(m[0], 30) | B(m[1], 28) | B(m[2], 26) | B(m[3], 24) | B(m[4], 22) | B(m[5], 20) | B(m[6], 18) |
               B(m[7], 16) | B(m[8], 14) | B(m[9], 12) | B(m[10], 10) | B(m[11], 8) | B(m[12], 6) | B(m[13], 4) |
               B(m[14], 2) | B(m[15], 0);
    o.vit[4] = B(p[15], 28) | B(p[14], 26) | B(p[13], 24) | B(p[12], 22) | B(p[11], 20) | B(p[10], 18) | B(p[9], 16) |
               B(p[8], 14) | B(p[7], 12) | B(p[6], 10) | B(p[5], 8) | B(p[4], 6) | B(p[3], 4) | B(p[2], 2) | B(p[1], 0);
    o.vit[5] = B(p[30], 28) | B(p[29], 26) | B(p[28], 24) | B(p[27], 22) | B(p[26], 20) | B(p[25], 18) | B(p[24], 16) |
               B(p[23], 14) | B(p[22], 12) | B(p[21], 10) | B(p[20], 8) | B(p[19], 6) | B(p[18], 4) | B(p[17], 2) |
               B(p[16], 0);
    o.vit[6] = B(p[45], 28) | B(p[44], 26) | B(p[43], 24) | B(p[42], 22) | B(p[41], 20) | B(p[40], 18) | B(p[39], 16) |
               B(p[38], 14) | B(p[37], 12) | B(p[36], 10) | B(p[35], 8) | B(p[34], 6) | B(p[33], 4) | B(p[32], 2) |
               B(p[31], 0);
    o.vit[7] = B(p[61], 30) | B(p[60], 28) | B(p[59], 26) | B(p[58], 24) | B(p[57], 22) | B(p[56], 20) | B(p[55], 18) |
               B(p[54], 16) | B(p[53], 14) | B(p[52], 12) | B(p[51], 10) | B(p[50], 8) | B(p[49], 6) | B(p[48], 4) |
               B(p[47], 2) | B(p[46], 0);
#undef B
    return o;
}

/* ---------------------------------------------------------- calibración IQ (ar5008_calib_iq) */

/* Coeficientes de corrección IQ a partir de las medidas acumuladas; false si no hay medidas útiles. */
static inline bool a58_iq_coef(uint32_t pwr_i, uint32_t pwr_q, int32_t iq_corr, uint32_t *i_coff_o, int32_t *q_coff_o)
{
    if (pwr_q == 0) return false;
    bool neg = iq_corr < 0;
    uint32_t corr = neg ? (uint32_t)(-(int64_t)iq_corr) : (uint32_t)iq_corr;
    uint32_t i_den = (pwr_i / 2 + pwr_q / 2) / 128;
    uint32_t q_den = pwr_q / 64;
    if (i_den == 0 || q_den == 0) return false;
    int32_t i_coff = (int32_t)(corr / i_den);
    int32_t q_coff = (int32_t)(pwr_i / q_den) - 64;
    if (!neg) i_coff = 0x40 - (i_coff & 0x3f);
    if (q_coff > 15) q_coff = 15;
    else if (q_coff <= -16) q_coff = -16;
    *i_coff_o = (uint32_t)i_coff & 0x7f;
    *q_coff_o = q_coff;
    return true;
}

/* ---------------------------------------------------------- descriptor de transmisión (ar5008_tx) */

typedef struct {
    uint32_t dados;                 /* dirección física del búfer */
    uint16_t len;                   /* bytes de la trama sin FCS */
    uint8_t  tipo_hw;               /* AR_FRAME_TYPE_* */
    bool     sem_ack;               /* multidifusión */
    bool     cifra_hw;              /* CCMP por la caché de claves */
    uint8_t  chave;                 /* entrada de la caché de claves */
    uint8_t  hw[4];                 /* código de tasa de cada serie */
    uint16_t dur[4];                /* duración de cada serie (µs) */
    uint8_t  cadeias;               /* máscara de cadenas de transmisión */
} a58_tx_t;

static inline void a58_tx_desc(struct ar_tx_desc *ds, const a58_tx_t *t)
{
    uint32_t *w = (uint32_t *)ds;
    for (unsigned i = 0; i < sizeof *ds / 4; i++) w[i] = 0;
    uint32_t totlen = (uint32_t)t->len + 4u + (t->cifra_hw ? 8u : 0u);   /* FCS (y el MIC del CCMP) */
    ds->ds_ctl0 = AR_TXC0_INTR_REQ | AR_TXC0_CLR_DEST_MASK | SM(AR_TXC0_XMIT_POWER, AR_MAX_RATE_POWER) |
                  SM(AR_TXC0_FRAME_LEN, totlen);
    ds->ds_ctl1 = SM(AR_TXC1_FRAME_TYPE, t->tipo_hw) | SM(AR_TXC1_BUF_LEN, t->len);
    if (t->sem_ack) ds->ds_ctl1 |= AR_TXC1_NO_ACK;
    uint32_t encr = AR_ENCR_TYPE_CLEAR;
    if (t->cifra_hw) {
        encr = AR_ENCR_TYPE_AES;
        ds->ds_ctl1 |= SM(AR_TXC1_DEST_IDX, t->chave);
        ds->ds_ctl0 |= AR_TXC0_DEST_IDX_VALID;
    }
    ds->ds_ctl6 = SM(AR_TXC6_ENCR_TYPE, encr);
    ds->ds_ctl2 = SM(AR_TXC2_XMIT_DATA_TRIES0, 2) | SM(AR_TXC2_XMIT_DATA_TRIES1, 2) | SM(AR_TXC2_XMIT_DATA_TRIES2, 2) |
                  SM(AR_TXC2_XMIT_DATA_TRIES3, 4) | AR_TXC2_DUR_UPDATE_ENA;
    ds->ds_ctl3 = SM(AR_TXC3_XMIT_RATE0, t->hw[0]) | SM(AR_TXC3_XMIT_RATE1, t->hw[1]) | SM(AR_TXC3_XMIT_RATE2, t->hw[2]) |
                  SM(AR_TXC3_XMIT_RATE3, t->hw[3]);
    ds->ds_ctl4 = SM(AR_TXC4_PACKET_DUR0, t->dur[0]) | SM(AR_TXC4_PACKET_DUR1, t->dur[1]);
    ds->ds_ctl5 = SM(AR_TXC5_PACKET_DUR2, t->dur[2]) | SM(AR_TXC5_PACKET_DUR3, t->dur[3]);
    ds->ds_ctl7 = SM(AR_TXC7_CHAIN_SEL0, t->cadeias) | SM(AR_TXC7_CHAIN_SEL1, t->cadeias) |
                  SM(AR_TXC7_CHAIN_SEL2, t->cadeias) | SM(AR_TXC7_CHAIN_SEL3, t->cadeias);
    ds->ds_ctl9 = SM(AR_TXC9_XMIT_POWER1, AR_MAX_RATE_POWER);
    ds->ds_ctl10 = SM(AR_TXC10_XMIT_POWER2, AR_MAX_RATE_POWER);
    ds->ds_ctl11 = SM(AR_TXC11_XMIT_POWER3, AR_MAX_RATE_POWER);
    ds->ds_data = t->dados;
    ds->ds_link = 0;
}

/* Fallos de una transmisión terminada (ar5008_tx_process): los del último intento más dos por serie agotada. */
static inline uint8_t a58_tx_falhas(uint32_t status1, uint32_t status9)
{
    return (uint8_t)(MS(status1, AR_TXS1_DATA_FAIL_CNT) + MS(status9, AR_TXS9_FINAL_IDX) * 2);
}

/* ---------------------------------------------------------- recepción (ar5008_rx_process) */

#define A58_RX_NADA     0   /* aún no ha llegado nada */
#define A58_RX_BOA      1
#define A58_RX_ERRO     2   /* CRC, PHY, descifrado o partida: se descarta */
#define A58_RX_CORROMPIDA 3 /* el estado se estropeó (el siguiente ya está hecho): se salta */

static inline int a58_rx_estado(uint32_t status1, uint32_t status8, bool seguinte_feito, uint32_t max_len, uint32_t *len)
{
    if (!(status8 & AR_RXS8_DONE)) return seguinte_feito ? A58_RX_CORROMPIDA : A58_RX_NADA;
    if (status1 & AR_RXS1_MORE) return A58_RX_ERRO;
    if (!(status8 & AR_RXS8_FRAME_OK)) return A58_RX_ERRO;
    if (status8 & (AR_RXS8_CRC_ERR | AR_RXS8_PHY_ERR | AR_RXS8_DECRYPT_CRC_ERR | AR_RXS8_MICHAEL_ERR)) return A58_RX_ERRO;
    *len = MS(status1, AR_RXS1_DATA_LEN);
    if (*len < 14 || *len > max_len) return A58_RX_ERRO;
    return A58_RX_BOA;
}

#endif
