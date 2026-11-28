// SPDX-License-Identifier: GPL-2.0-or-later
/* wifi_iwlwifi.c - Intel iwlwifi (AX201 CNVi y AX210 PCIe), D516. EXPERIMENTAL, sin probar en hardware.
 *
 * Fase A: arrancar la tarjeta, cargar el firmware de Intel y leer la NVM, con la secuencia de iwx(4) de
 * OpenBSD (iwx_preinit: iwx_start_hw + iwx_run_init_mvm_ucode + iwx_stop_device) escrita aqui de nuevo:
 *   1. PCI: memoria ya habilitada por la BIOS (si no, no se toca), bus master, INTx apagado.
 *   2. Identificacion (CSR_HW_REV, CSR_HW_RF_ID) y variante (iwl_escolher_variante): si no es una
 *      AX201/AX210 conocida, se para aqui sin escribir nada en la tarjeta.
 *   3. iwx_prepare_card_hw, iwx_start_hw (con la parte de las CNVi), iwx_apm_init, MSI en UREG_CHICK.
 *   4. Firmware: cada seccion en su DMA, «context info» (gen2 o gen3 con IML), CPU_INIT_RUN.
 *   5. Sondeo de CSR_INT y de la cola RX: ALIVE (con la version del firmware y la SKU).
 *   6. AX210: el timbre del PNVM (sin el fichero: el firmware sigue sin el); INIT_EXTENDED_CFG,
 *      NVM_ACCESS_COMPLETE, INIT_COMPLETE; NVM_GET_INFO; MAC de los CSR (strap u OTP).
 *   7. Parar (iwx_stop_device: RX DMA parada, apm_stop, reinicio), bus master fuera y liberar la memoria.
 * CSR_INT_MASK queda SIEMPRE a 0: ninguna interrupcion llega a la CPU (sin MSI todavia, D519).
 * Cada espera tiene su plazo medido con el TSC; cada paso deja una linea [IWL] en el registro. */
#include "wifi_iwlwifi.h"
#include "console.h"
#include "info_hardware.h"
#include "memoria.h"
#include "paginacao.h"
#include "pci.h"
#include "portas.h"
#include "texto.h"
#include "vfs.h"
#include "wifi_pcie_logica.h"

#define IWL_REGS_BYTES 0x4000u      /* la BAR0 de estas tarjetas mide 16 KB */
#define IWL_SONDA_BYTES 0x1000u
#define IWL_ESPERA     200000u      /* sondeo de la fase 2 (sin reloj): solo un tope */
#define DIR_FW_IWL     "/lib/firmware/iwlwifi/"

static iwl_info_t inf;
static volatile uint8_t *regs;
static volatile uint8_t *iwl_regs;  /* el de la sonda (fase 2, aparte) */

static uint32_t rd(uint32_t off) { return *(volatile uint32_t *)(regs + off); }
static void wr(uint32_t off, uint32_t v) { *(volatile uint32_t *)(regs + off) = v; }
static void setb(uint32_t off, uint32_t b) { wr(off, rd(off) | b); }
static void clrb(uint32_t off, uint32_t b) { wr(off, rd(off) & ~b); }
static void barreira(void) { __asm__ volatile("mfence" ::: "memory"); }
static bool ax210(void) { return inf.var.familia == IWL_FAM_AX210; }

/* ------------------------------------------------------------ tiempo */

static inline uint64_t tsc(void)
{
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (uint64_t)hi << 32 | lo;
}

static uint64_t tsc_us(void) { uint32_t k = hw_tsc_khz(); return k ? (k + 999) / 1000 : 0; }

static void esperar_us(uint32_t us)
{
    uint64_t mhz = tsc_us();
    if (!mhz) { while (us--) porta_pausa(); return; }
    uint64_t fim = tsc() + mhz * us;
    while (tsc() < fim) __asm__ volatile("pause");
}

/* iwx_poll_bit: espera a que (reg & mascara) == (bits & mascara), como mucho «us» microsegundos. */
static bool sondar(uint32_t reg, uint32_t bits, uint32_t mascara, uint32_t us)
{
    for (;;) {
        if ((rd(reg) & mascara) == (bits & mascara)) return true;
        if (us < 10) return false;
        us -= 10;
        esperar_us(10);
    }
}

/* ------------------------------------------------------------ PRPH y el «nic lock» */

static int travas;

static uint32_t prph_rd(uint32_t a)
{
    wr(IWL_HBUS_TARG_PRPH_RADDR, iwl_prph_endereco(a, ax210()));
    barreira();
    return rd(IWL_HBUS_TARG_PRPH_RDAT);
}

static void prph_wr(uint32_t a, uint32_t v)
{
    wr(IWL_HBUS_TARG_PRPH_WADDR, iwl_prph_endereco(a, ax210()));
    barreira();
    wr(IWL_HBUS_TARG_PRPH_WDAT, v);
}

static void umac_wr(uint32_t a, uint32_t v) { prph_wr(a + inf.var.umac_prph, v); }
static uint32_t umac_rd(uint32_t a) { return prph_rd(a + inf.var.umac_prph); }

static bool trava(void)
{
    if (travas > 0) { travas++; return true; }
    setb(IWL_CSR_GP_CNTRL, IWL_GP_MAC_ACCESS_REQ);
    esperar_us(2);
    if (sondar(IWL_CSR_GP_CNTRL, IWL_GP_MAC_CLOCK_READY, IWL_GP_MAC_CLOCK_READY | IWL_GP_GOING_TO_SLEEP, 150000)) { travas++; return true; }
    klog("[IWL] no se pudo despertar la MAC (MAC_ACCESS_REQ, GP_CNTRL %08x)\n", rd(IWL_CSR_GP_CNTRL));
    return false;
}

static void destrava(void)
{
    if (travas > 0 && --travas == 0) clrb(IWL_CSR_GP_CNTRL, IWL_GP_MAC_ACCESS_REQ);
}

static int prph_bits(uint32_t reg, uint32_t poner, uint32_t quitar)
{
    if (!trava()) return -1;
    prph_wr(reg, (prph_rd(reg) & ~quitar) | poner);
    destrava();
    return 0;
}

/* ------------------------------------------------------------ memoria DMA (zona baja: puntero = direccion) */

typedef struct { uint32_t fis, pags; } dma_t;

static bool dma_alocar(dma_t *m, uint32_t bytes)
{
    m->pags = (bytes + PAGINA - 1) / PAGINA;
    m->fis = memfisica_alocar_seguidas(m->pags);
    if (!m->fis) { m->pags = 0; return false; }
    memset((void *)m->fis, 0, m->pags * PAGINA);
    return true;
}

static void dma_liberar(dma_t *m)
{
    if (m->fis) memfisica_liberar_seguidas(m->fis, m->pags);
    m->fis = m->pags = 0;
}

static dma_t d_ctxt, d_scratch, d_pinfo, d_tfd, d_cmd, d_rxl, d_rxu, d_rxe, d_iml, d_grande, d_tfd1, d_bc1;   /* d_tfd1/d_bc1: cola 1 (fase C) */
static uint32_t txb[IWL_TX_N / 2];   /* fase C: una página por cada dos huecos de la cola 1 (2 KB cada uno) */   /* d_grande: órdenes de más de 312 bytes (la búsqueda) */
static dma_t d_sec[IWL_MAX_SECOES];
static uint32_t rxb[IWL_RX_N];
static uint64_t sec_fis[IWL_MAX_SECOES];
static iwl_fw_t fw;

static void dma_tudo_liberar(void)
{
    dma_t *v[] = { &d_ctxt, &d_scratch, &d_pinfo, &d_tfd, &d_cmd, &d_rxl, &d_rxu, &d_rxe, &d_iml, &d_grande, &d_tfd1, &d_bc1 };
    for (uint32_t i = 0; i < IWL_TX_N / 2; i++) if (txb[i]) { memfisica_liberar(txb[i]); txb[i] = 0; }
    for (uint32_t i = 0; i < sizeof v / sizeof v[0]; i++) dma_liberar(v[i]);
    for (uint32_t i = 0; i < IWL_MAX_SECOES; i++) dma_liberar(&d_sec[i]);
    for (uint32_t i = 0; i < IWL_RX_N; i++) if (rxb[i]) { memfisica_liberar(rxb[i]); rxb[i] = 0; }
}

static bool dma_filas(void)
{
    if (!dma_alocar(&d_ctxt, PAGINA) || !dma_alocar(&d_tfd, IWL_TX_N * IWL_TFD_TAM) ||
        !dma_alocar(&d_cmd, IWL_TX_N * IWL_CMD_SLOT) || !dma_alocar(&d_rxe, PAGINA) ||
        !dma_alocar(&d_rxl, IWL_RX_N * (ax210() ? 16u : 8u)) || !dma_alocar(&d_rxu, IWL_RX_N * (ax210() ? 32u : 4u)) ||
        !dma_alocar(&d_grande, 2 * PAGINA))
        return false;
    if (ax210() && (!dma_alocar(&d_scratch, PAGINA) || !dma_alocar(&d_pinfo, PAGINA))) return false;
    for (uint32_t i = 0; i < IWL_RX_N; i++) {
        rxb[i] = memfisica_alocar();
        if (!rxb[i]) return false;
        memset((void *)rxb[i], 0, IWL_RBUF);
        iwl_rx_desc((uint8_t *)d_rxl.fis, ax210(), i, rxb[i]);
    }
    return true;
}

/* ------------------------------------------------------------ cola RX y comandos */

static uint32_t rx_cur, tx_cur, tx_hw;
static volatile bool v_alive, v_init, v_pnvm, v_cmd, v_cmd_falhou;
static int cmd_idx = -1;
static uint8_t resp[1024];
static uint32_t nresp, n_notif, n_erro_fw;

/* Fase C: lo que hay montado en la tarjeta para la conexión y la cola de envío 1. */
static bool fila1, ctx_phy, ctx_mac, ctx_bind, ctx_sta, assoc_feita;
static uint32_t tx1_cur, tx1_hw, tx1_tail, tx_falhas, tx_ok, tx_cheia;
static uint8_t c_canal, c_bssid[6];
static iwl_quadro_t cb_rx;   /* recepción fuera de la búsqueda */

/* Fase B: la búsqueda en curso (tramas al que llama) y su fin. */
static iwl_quadro_t cb_busca;
static volatile bool v_busca_fim;
static uint32_t n_quadros, n_descartados, n_iter;
static uint8_t q_tmp[IWL_RBUF];

static void quadro_rx(const iwl_pacote_t *p)
{
    const uint8_t *q;
    uint8_t canal;
    int dbm;
    bool pad;
    uint32_t n = iwl_mpdu_ler(p->dados, p->ndados, ax210(), &q, &canal, &dbm, &pad);
    if (!n) { n_descartados++; return; }
    if (pad) {   /* quitar los 2 bytes de relleno tras la cabecera 802.11 (iwx hace lo mismo) */
        uint32_t h = iwl_cab80211(q);
        if (n < h + 2) { n_descartados++; return; }
        memcpy(q_tmp, q, h);
        memcpy(q_tmp + h, q + h + 2, n - h - 2);
        q = q_tmp;
        n -= 2;
    }
    n_quadros++;
    if (cb_busca) cb_busca(q, n, dbm, canal);
    else if (cb_rx) cb_rx(q, n, dbm, canal);
}

static void tx_resposta(const iwl_pacote_t *p);

static void tratar(const iwl_pacote_t *p)
{
    if ((p->id & 0xff) == 0xc1 && (p->id >> 8) <= IWL_GRUPO_LONGO && (p->qid & 0x80)) { quadro_rx(p); return; }   /* REPLY_RX_MPDU */
    if ((p->id & 0xff) == 0x0f && (p->id >> 8) <= IWL_GRUPO_LONGO && (p->qid & 0x80)) {                          /* SCAN_COMPLETE_UMAC */
        if (p->ndados >= 8) klog("[IWL] busqueda terminada: estado %u, ultimo pase %u\n", p->dados[6], p->dados[5]);
        v_busca_fim = true;
        return;
    }
    if ((p->id & 0xff) == 0xb5 && (p->id >> 8) <= IWL_GRUPO_LONGO && (p->qid & 0x80)) {                          /* SCAN_ITERATION_COMPLETE */
        n_iter++;
        if (p->ndados >= 8) klog("[IWL] pase de busqueda: %u canales, estado %u\n", p->dados[4], p->dados[5]);
        return;
    }
    if (p->id == IWL_ALIVE) {
        if (!iwl_alive_ler(p->dados, p->ndados, fw.alive_ver, &inf.alive))
            klog("[IWL] ALIVE de %u bytes que no se entiende (version %u segun el firmware)\n", p->ndados, fw.alive_ver);
        v_alive = true;
        return;
    }
    if (p->id == IWL_INIT_COMPLETE) { v_init = true; return; }
    if (p->id == IWL_PNVM_INIT_DONE) { v_pnvm = true; return; }
    if (p->id == IWL_REPLY_ERROR) {
        n_erro_fw++;
        klog("[IWL] REPLY_ERROR del firmware: %02x %02x %02x %02x %02x %02x %02x %02x\n", p->ndados > 0 ? p->dados[0] : 0,
             p->ndados > 1 ? p->dados[1] : 0, p->ndados > 2 ? p->dados[2] : 0, p->ndados > 3 ? p->dados[3] : 0,
             p->ndados > 4 ? p->dados[4] : 0, p->ndados > 5 ? p->dados[5] : 0, p->ndados > 6 ? p->dados[6] : 0,
             p->ndados > 7 ? p->dados[7] : 0);
    }
    if (!(p->qid & 0x80) && (p->qid & 0x7f) == 0 && cmd_idx >= 0 && p->idx == (uint8_t)cmd_idx) {
        nresp = p->ndados < sizeof resp ? p->ndados : sizeof resp;
        memcpy(resp, p->dados, nresp);
        v_cmd_falhou = (p->grupo & IWL_CMD_FALHOU) != 0;
        v_cmd = true;
        return;
    }
    if ((p->id & 0xff) == IWL_TX_CMD && (p->qid & 0x7f) == IWL_TXQ_DADOS) { tx_resposta(p); return; }   /* fase C */
    if ((p->id & 0xffff) == IWL_ID(0x3, 0xfb) || (p->id & 0xff) == 0xc5 || (p->id & 0xffff) == IWL_ID(0x5, 0xf5)) return;   /* sesión, BA, sin datos */
    if (n_notif++ < 16) klog("[IWL] aviso %04x (qid %02x idx %u, %u bytes) sin atender\n", p->id, p->qid, p->idx, p->ndados);
}

static uint32_t rx_indice_hw(void)
{
    __asm__ volatile("" ::: "memory");
    return *(volatile uint16_t *)d_rxe.fis & 0xfff & (IWL_RX_N - 1);   /* closed_rb_num (22000) o el u16 (AX210) */
}

static void rx_atender(void)
{
    uint32_t hw = rx_indice_hw();
    if (hw == rx_cur) return;
    while (rx_cur != hw) {
        const uint8_t *b = (const uint8_t *)rxb[rx_cur];
        uint32_t off = 0;
        iwl_pacote_t p;
        while ((off = iwl_pacote_ler(b, IWL_RBUF, off, &p)) != 0) {
            tratar(&p);
            if (ax210()) break;   /* la AX210 manda un paquete por bufer */
        }
        rx_cur = (rx_cur + 1) % IWL_RX_N;
    }
    uint32_t w = hw ? hw - 1 : IWL_RX_N - 1;
    wr(IWL_RFH_Q0_FRBDCB_WIDX, w & ~7u);
}

static volatile bool v_sw_err, v_hw_err, v_sumiu;

/* Lo que haria la interrupcion (iwx_intr), por sondeo. */
static void atender(void)
{
    uint32_t r = rd(IWL_CSR_INT);
    if (r == 0xffffffffu || (r & 0xfffffff0u) == 0xa5a5a5a0u) { v_sumiu = true; return; }
    if (r) {
        wr(IWL_CSR_INT, r);
        if (r & IWL_INT_ALIVE) {   /* el firmware ya configuro la RFH: los buferes libres otra vez */
            for (uint32_t i = 0; i < IWL_RX_N; i++) iwl_rx_desc((uint8_t *)d_rxl.fis, ax210(), i, rxb[i]);
            barreira();
            wr(IWL_RFH_Q0_FRBDCB_WIDX, 8);
        }
        if (r & (IWL_INT_FH_RX | IWL_INT_SW_RX)) wr(IWL_CSR_FH_INT_STATUS, IWL_FH_INT_RX_MASK);
        if (r & IWL_INT_SW_ERR) v_sw_err = true;
        if (r & IWL_INT_HW_ERR) v_hw_err = true;
        if (r & IWL_INT_RF_KILL) inf.rfkill = !(rd(IWL_CSR_GP_CNTRL) & IWL_GP_HW_RF_KILL_SW);
    }
    rx_atender();
}

/* Sondea hasta que *cond o el plazo; false si vence o si la tarjeta da error. */
static bool esperar(volatile bool *cond, uint32_t ms)
{
    uint64_t mhz = tsc_us();
    uint64_t fim = tsc() + (mhz ? mhz : 1000) * 1000ull * ms;
    uint32_t voltas = ms * 20;
    for (;;) {
        atender();
        if (*cond) return true;
        if (v_sw_err || v_hw_err || v_sumiu) return false;
        if (mhz ? tsc() >= fim : voltas-- == 0) return false;
        esperar_us(50);
    }
}

static void erro_fw_mostrar(void)
{
    uint32_t a = inf.alive.umac_err ? inf.alive.umac_err : fw.umac_err;
    if (!a || !trava()) return;
    uint32_t v[8];
    wr(IWL_HBUS_TARG_MEM_RADDR, a);
    for (int i = 0; i < 8; i++) v[i] = rd(IWL_HBUS_TARG_MEM_RDAT);
    destrava();
    klog("[IWL] tabla de error de la UMAC en %08x: %08x %08x %08x %08x %08x %08x %08x %08x\n", a, v[0], v[1], v[2], v[3], v[4],
         v[5], v[6], v[7]);
}

/* Manda un comando a la cola 0 y espera su respuesta (iwx_send_cmd, sincrono). */
static int cmd_enviar(uint32_t id, const void *dados, uint16_t n, uint32_t ms)
{
    uint32_t idx = tx_cur;
    uint32_t fis = d_cmd.fis + idx * IWL_CMD_SLOT;
    if (n > IWL_CMD_SLOT - IWL_CMD_CAB) {   /* las grandes (la búsqueda, 1940 bytes) van en su propio bufer, como iwx */
        if (n + IWL_CMD_CAB > d_grande.pags * PAGINA) return -1;
        fis = d_grande.fis;
    }
    uint32_t total = iwl_cmd_montar((uint8_t *)fis, id, (uint8_t)idx, dados, n);
    iwl_tfd_montar((uint8_t *)d_tfd.fis + idx * IWL_TFD_TAM, fis, total);
    v_cmd = v_cmd_falhou = false;
    nresp = 0;
    cmd_idx = (int)idx;
    barreira();
    tx_cur = (tx_cur + 1) % IWL_TX_N;
    tx_hw = (tx_hw + 1) % inf.var.max_tfd;
    wr(IWL_HBUS_TARG_WRPTR, tx_hw);   /* qid 0 en los bits 16+ */
    bool ok = esperar(&v_cmd, ms);
    cmd_idx = -1;
    if (!ok) return -1;
    return v_cmd_falhou ? -2 : 0;
}

/* ------------------------------------------------------------ arranque del hardware (iwx_start_hw) */

static bool set_hw_ready(void)
{
    setb(IWL_CSR_HW_IF_CONFIG, IWL_HW_IF_NIC_READY);
    bool ok = sondar(IWL_CSR_HW_IF_CONFIG, IWL_HW_IF_NIC_READY, IWL_HW_IF_NIC_READY, 50);
    if (ok) setb(IWL_CSR_MBOX_SET, IWL_MBOX_OS_ALIVE);
    return ok;
}

static bool preparar(void)
{
    if (set_hw_ready()) return true;
    setb(IWL_CSR_LINK_PWR_MGMT, IWL_LINK_PWR_OFF);
    esperar_us(1000);
    for (int k = 0; k < 10; k++) {
        setb(IWL_CSR_HW_IF_CONFIG, IWL_HW_IF_PREPARE);
        for (uint32_t t = 0; t < 150000; t += 200) {
            if (set_hw_ready()) return true;
            esperar_us(200);
        }
        esperar_us(25000);
    }
    return false;
}

static void sw_reset(void) { setb(IWL_CSR_RESET, IWL_RESET_SW_RESET); esperar_us(5000); }

static bool apm_init(void)
{
    setb(IWL_CSR_GIO_CHICKEN, IWL_GIO_CHICKEN_L1A_NO_L0S);
    setb(IWL_CSR_HPET_MEM, IWL_HPET_MEM_VAL);
    setb(IWL_CSR_HW_IF_CONFIG, IWL_HW_IF_HAP_WAKE_L1A);
    setb(IWL_CSR_GIO, IWL_GIO_L0S_DISABLED);
    setb(IWL_CSR_GP_CNTRL, IWL_GP_INIT_DONE);
    return sondar(IWL_CSR_GP_CNTRL, IWL_GP_MAC_CLOCK_READY, IWL_GP_MAC_CLOCK_READY, 25000);
}

static void apm_stop(void)
{
    setb(IWL_CSR_LINK_PWR_MGMT, IWL_LINK_PWR_OFF);
    setb(IWL_CSR_HW_IF_CONFIG, IWL_HW_IF_PREPARE | IWL_HW_IF_ENABLE_PME);
    esperar_us(1000);
    clrb(IWL_CSR_LINK_PWR_MGMT, IWL_LINK_PWR_OFF);
    esperar_us(5000);
    setb(IWL_CSR_RESET, IWL_RESET_STOP_MASTER);
    if (!sondar(IWL_CSR_RESET, IWL_RESET_MASTER_OFF, IWL_RESET_MASTER_OFF, 100)) klog("[IWL] parar: el DMA no confirma la parada (STOP_MASTER)\n");
    clrb(IWL_CSR_GP_CNTRL, IWL_GP_INIT_DONE);
}

static void ints_apagar(void)
{
    wr(IWL_CSR_INT_MASK, 0);
    wr(IWL_CSR_INT, 0xffffffffu);
    wr(IWL_CSR_FH_INT_STATUS, 0xffffffffu);
}

static int start_hw(const char **motivo)
{
    inf.passo = "preparar (NIC_READY)";
    if (!preparar()) { *motivo = "la tarjeta no confirma NIC_READY (otro dueño o apagada)"; return -1; }
    if (!ax210()) {   /* 22000: el bit de persistencia (iwx_clear_persistence_bit) */
        inf.passo = "bit de persistencia";
        uint32_t hpm = prph_rd(IWL_PRPH_HPM_DEBUG);
        if (hpm != 0xa5a5a5a0u && (hpm & IWL_PRPH_PERSISTENCE_BIT)) {
            if (prph_rd(IWL_PRPH_WPROT_22000) & IWL_PRPH_WFPM_ACCESS) { *motivo = "no se puede quitar el bit de persistencia"; return -1; }
            prph_wr(IWL_PRPH_HPM_DEBUG, hpm & ~IWL_PRPH_PERSISTENCE_BIT);
        }
    }
    inf.passo = "reinicio";
    sw_reset();
    if (inf.var.integrada) {   /* CNVi: INIT_DONE, reloj, power gating forzado y otro reinicio */
        inf.passo = "power gating (CNVi)";
        setb(IWL_CSR_GP_CNTRL, IWL_GP_INIT_DONE);
        esperar_us(20);
        if (!sondar(IWL_CSR_GP_CNTRL, IWL_GP_MAC_CLOCK_READY, IWL_GP_MAC_CLOCK_READY, 25000)) { *motivo = "el reloj de la MAC no se estabiliza (CNVi)"; return -1; }
        if (prph_bits(IWL_PRPH_HIPM_GEN_CFG, IWL_HIPM_FORCE_ACTIVE, 0) < 0) { *motivo = "power gating: sin acceso a la MAC"; return -1; }
        esperar_us(20);
        if (prph_bits(IWL_PRPH_HIPM_GEN_CFG, IWL_HIPM_PG_EN | IWL_HIPM_SLP_EN, 0) < 0) { *motivo = "power gating: sin acceso a la MAC"; return -1; }
        esperar_us(20);
        if (prph_bits(IWL_PRPH_HIPM_GEN_CFG, 0, IWL_HIPM_FORCE_ACTIVE) < 0) { *motivo = "power gating: sin acceso a la MAC"; return -1; }
        sw_reset();
    }
    inf.passo = "apm_init";
    if (!apm_init()) { *motivo = "el reloj de la MAC no se estabiliza (apm_init)"; return -1; }
    inf.passo = "MSI (UREG_CHICK)";
    if (trava()) { umac_wr(IWL_PRPH_UREG_CHICK, IWL_UREG_CHICK_MSI_ENABLE); destrava(); }
    setb(IWL_CSR_GP_CNTRL, IWL_GP_RFKILL_WAKE_L1A);
    inf.rfkill = !(rd(IWL_CSR_GP_CNTRL) & IWL_GP_HW_RF_KILL_SW);
    klog("[IWL] hardware listo (GP_CNTRL %08x, HW_IF_CONFIG %08x); interruptor de radio %s\n", rd(IWL_CSR_GP_CNTRL),
         rd(IWL_CSR_HW_IF_CONFIG), inf.rfkill ? "APAGADO (la NVM se lee igual)" : "encendido");
    return 0;
}

/* iwx_stop_device, sin las colas de datos (aun no hay). Tambien sirve tras un fallo a medias. */
static void parar(void)
{
    ints_apagar();
    if (trava()) {
        if (ax210()) umac_wr(IWL_PRPH_RFH_DMA_CFG_G3, 0); else prph_wr(IWL_PRPH_RFH_DMA_CFG, 0);
        for (int k = 0; k < 1000; k++) {
            uint32_t s = ax210() ? umac_rd(IWL_PRPH_RFH_STATUS_G3) : prph_rd(IWL_PRPH_RFH_STATUS);
            if (s & IWL_RXF_DMA_IDLE) break;
            esperar_us(10);
        }
        destrava();
    }
    clrb(IWL_CSR_GP_CNTRL, IWL_GP_MAC_ACCESS_REQ);
    travas = 0;
    apm_stop();
    sw_reset();
    ints_apagar();
}

/* ------------------------------------------------------------ firmware */

static int fw_carregar(const uint8_t *bin, const char **motivo)
{
    inf.passo = "copiar el firmware a DMA";
    for (uint32_t i = 0; i < fw.nsec; i++) {
        sec_fis[i] = 0;
        if (fw.sec[i].devoff == IWL_SEP_CPU1_CPU2 || fw.sec[i].devoff == IWL_SEP_PAGING) continue;
        if (!dma_alocar(&d_sec[i], fw.sec[i].tam)) { *motivo = "sin memoria para las secciones del firmware"; return -1; }
        memcpy((void *)d_sec[i].fis, bin + fw.sec[i].ini, fw.sec[i].tam);
        sec_fis[i] = d_sec[i].fis;
    }
    iwl_ctxt_dir_t a;
    memset(&a, 0, sizeof a);
    a.rx_livres = d_rxl.fis;
    a.rx_usados = d_rxu.fis;
    a.rx_estado = d_rxe.fis;
    a.cmd_fila = d_tfd.fis;
    a.prph_info = d_pinfo.fis;
    a.prph_scratch = d_scratch.fis;
    a.hw_rev = (uint16_t)rd(IWL_CSR_HW_REV);
    inf.passo = "context info";
    if (ax210()) {
        if (!fw.iml_tam) { *motivo = "el firmware de la AX210 no trae IML"; return -1; }
        if (!dma_alocar(&d_iml, fw.iml_tam)) { *motivo = "sin memoria para el IML"; return -1; }
        memcpy((void *)d_iml.fis, bin + fw.iml_ini, fw.iml_tam);
        iwl_ctxt3_montar((uint8_t *)d_ctxt.fis, (uint8_t *)d_scratch.fis, &a, &fw, sec_fis);
        barreira();
        wr(IWL_CSR_CTXT_INFO_ADDR, d_ctxt.fis);
        wr(IWL_CSR_CTXT_INFO_ADDR + 4, 0);
        wr(IWL_CSR_IML_DATA_ADDR, d_iml.fis);
        wr(IWL_CSR_IML_DATA_ADDR + 4, 0);
        wr(IWL_CSR_IML_SIZE_ADDR, fw.iml_tam);
        setb(IWL_CSR_HW_IF_CONFIG, IWL_AUTO_FUNC_BOOT_ENA);
    } else {
        iwl_ctxt_montar((uint8_t *)d_ctxt.fis, &a, &fw, sec_fis);
        barreira();
        wr(IWL_CSR_CTXT_INFO_BA, d_ctxt.fis);   /* dos escrituras de 32 bits: la de 64 no vale en la AX201 */
        wr(IWL_CSR_CTXT_INFO_BA + 4, 0);
    }
    inf.passo = "arrancar la CPU de la tarjeta (CPU_INIT_RUN)";
    if (!trava()) { *motivo = "sin acceso a la MAC para arrancar el firmware"; return -1; }
    if (!ax210() && inf.var.integrada) {   /* iwx_set_ltr */
        prph_wr(IWL_PRPH_HPM_MAC_LTR, IWL_HPM_MAC_LTR_TODO);
        prph_wr(IWL_PRPH_HPM_UMAC_LTR, IWL_LTR_ARRANQUE);
    } else if (!inf.var.integrada) wr(IWL_CSR_LTR_LONG_VAL, IWL_LTR_ARRANQUE);
    if (ax210()) umac_wr(IWL_PRPH_CPU_INIT_RUN, 1); else prph_wr(IWL_PRPH_CPU_INIT_RUN, 1);
    destrava();
    return 0;
}

/* ------------------------------------------------------------ fase A */

static bool pci_achar(pci_disp_t *o)
{
    pci_disp_t v[64];
    int n = pci_listar(v, 64);
    for (int i = 0; i < n; i++) {
        const wpci_chip_t *c = wpci_buscar(v[i].fabricante, v[i].modelo);
        if (c && c->fam == WPCI_FAM_INTEL_IWL) { *o = v[i]; return true; }
    }
    return false;
}

bool iwl_procurar(void)
{
    inf.achada = pci_achar(&inf.pci);
    return inf.achada;
}

const iwl_info_t *iwl_info(void) { return &inf; }

static bool hw_tocado, bus_master;   /* para saber que hay que deshacer al salir */

static int fase_a(const char **motivo, uint8_t **bin_out)
{
    const pci_disp_t *d = &inf.pci;
    inf.passo = "PCI";
    uint32_t cmd = pci_le32(d, 0x04);
    if (!(cmd & 0x2)) { *motivo = "la BIOS no habilito la memoria del dispositivo (no se toca)"; return -1; }
    uint32_t bar = pci_le32(d, 0x10);
    if (bar & 1) { *motivo = "la BAR0 no es de memoria"; return -1; }
    fis_t fis = bar & ~0xfu;
    if ((bar & 6) == 4) fis |= (fis_t)pci_le32(d, 0x14) << 32;   /* BAR de 64 bits (D510) */
    if (!fis) { *motivo = "la BIOS no asigno la BAR0"; return -1; }
    if (!regs) regs = (volatile uint8_t *)janela_mapear_tipo(fis, IWL_REGS_BYTES, PG_PCD | PG_PWT);
    if (!regs) { *motivo = "no se pudo mapear la BAR0"; return -1; }
    /* identificacion antes de escribir nada en la tarjeta */
    inf.hw_rev = rd(IWL_CSR_HW_REV);
    inf.rf_id = rd(IWL_CSR_HW_RF_ID);
    iwl_rev_t r = iwl_decodificar_rev(inf.hw_rev);
    iwl_rf_t f = iwl_decodificar_rf(inf.rf_id);
    klog("[IWL] %04x:%04x BAR0 %x%08x: CSR_HW_REV %08x (MAC %03x %s, paso %u) CSR_HW_RF_ID %08x (radio %03x %s)\n",
         d->fabricante, d->modelo, (uint32_t)(fis >> 32), (uint32_t)fis, inf.hw_rev, r.tipo, iwl_nome_mac(r.tipo), r.guion,
         inf.rf_id, f.tipo, iwl_nome_rf(f.tipo));
    inf.passo = "variante";
    if (iwl_escolher_variante(d->modelo, inf.hw_rev, inf.rf_id, &inf.var, motivo) < 0) return -1;
    klog("[IWL] variante: %s; firmware %s%s%s\n", inf.var.nome, inf.var.fw, inf.var.pnvm ? " + " : "", inf.var.pnvm ? inf.var.pnvm : "");

    inf.passo = "leer el firmware";
    static char ruta[96];
    snformatar(ruta, sizeof ruta, DIR_FW_IWL "%s", inf.var.fw);
    uint8_t *bin;
    uint32_t nbin;
    if (vfs_ler_inteiro(ruta, &bin, &nbin) < 0) { *motivo = "falta el firmware en /lib/firmware/iwlwifi (tools/iwlwifi_firmware.sh)"; return -1; }
    *bin_out = bin;
    const char *e = "";
    if (iwl_fw_analisar(bin, nbin, &fw, &e) < 0) { klog("[IWL] %s: %s\n", ruta, e); *motivo = "el firmware no se entiende (ver el registro)"; return -1; }
    snformatar(inf.fw_versao, sizeof inf.fw_versao, fw.versao[0] >= 35 ? "%u.%08x.%u" : "%u.%u.%u", fw.versao[0], fw.versao[1], fw.versao[2]);
    klog("[IWL] firmware %s (%u bytes, «%s»): %u secciones (LMAC %u, UMAC %u, paginacion %u), IML %u bytes, ALIVE v%u, NVM v%s\n",
         inf.fw_versao, nbin, fw.texto, fw.nsec, fw.n_lmac, fw.n_umac, fw.n_paging, fw.iml_tam, fw.alive_ver, fw.api_nvm_v4 ? "4" : "3");

    inf.passo = "PCI (bus master)";
    bus_master = true;
    pci_escreve32(d, 0x04, (cmd | 0x4u | 0x400u) & 0xffffu);   /* bus master; INTx apagado: no se quiere ninguna interrupcion */
    uint32_t r40 = pci_le32(d, 0x40);
    pci_escreve32(d, 0x40, r40 & ~0xff00u);                    /* «retry timeout» a 0 (iwx, Linux) */
    ints_apagar();

    inf.passo = "memoria DMA";
    if (!dma_filas()) { *motivo = "sin memoria para las colas (unos 2,3 MB por debajo de 2 GB)"; return -1; }
    hw_tocado = true;
    if (start_hw(motivo) < 0) return -1;

    /* iwx_start_fw */
    inf.passo = "nic_init";
    wr(IWL_CSR_INT, 0xffffffffu);
    ints_apagar();
    wr(IWL_CSR_UCODE_GP1_CLR, IWL_GP1_SW_BIT_RFKILL);
    wr(IWL_CSR_UCODE_GP1_CLR, IWL_GP1_CMD_BLOCKED);
    wr(IWL_CSR_INT, 0xffffffffu);
    if (!apm_init()) { *motivo = "el reloj de la MAC no se estabiliza (nic_init)"; return -1; }
    if (!ax210()) wr(IWL_CSR_HW_IF_CONFIG, iwl_nic_config(rd(IWL_CSR_HW_IF_CONFIG), inf.hw_rev, fw.phy_sku));
    *(volatile uint8_t *)(regs + IWL_CSR_INT_COALESCING) = IWL_HOST_INT_TIMEOUT_DEF;
    setb(IWL_CSR_SHADOW_CTRL, 0x800fffffu);
    rx_cur = tx_cur = tx_hw = 0;
    v_alive = v_init = v_pnvm = v_cmd = v_sw_err = v_hw_err = v_sumiu = false;
    n_notif = n_erro_fw = 0;
    if (fw_carregar(bin, motivo) < 0) return -1;

    inf.passo = "esperar ALIVE";
    uint64_t t0 = tsc();
    bool ok = esperar(&v_alive, 1000);
    uint64_t mhz = tsc_us();
    inf.ms_alive = mhz ? (uint32_t)((tsc() - t0) / (mhz * 1000)) : 0;
    if (!ok || inf.alive.estado != IWL_ALIVE_OK) {
        klog("[IWL] sin ALIVE bueno tras %u ms: CSR_INT %08x GP_CNTRL %08x RESET %08x RX %u/%u%s%s%s, estado %04x\n", inf.ms_alive,
             rd(IWL_CSR_INT), rd(IWL_CSR_GP_CNTRL), rd(IWL_CSR_RESET), rx_cur, rx_indice_hw(), v_sw_err ? ", ERROR DEL FIRMWARE" : "",
             v_hw_err ? ", ERROR DEL HARDWARE" : "", v_sumiu ? ", LA TARJETA NO RESPONDE" : "", inf.alive.estado);
        if (v_sw_err) erro_fw_mostrar();
        *motivo = v_alive ? "ALIVE con estado de error" : v_sw_err ? "el firmware fallo al arrancar" : "el firmware no respondio (sin ALIVE en 1 s)";
        return -1;
    }
    klog("[IWL] ALIVE en %u ms (v%u): LMAC %u.%u, UMAC %u.%u, SKU %08x %08x %08x\n", inf.ms_alive, inf.alive.versao,
         inf.alive.lmac_maior, inf.alive.lmac_menor, inf.alive.umac_maior, inf.alive.umac_menor, inf.alive.sku[0], inf.alive.sku[1],
         inf.alive.sku[2]);
    /* las secciones (salvo la paginacion) ya no hacen falta; el IML tampoco */
    for (uint32_t i = 0; i < fw.nsec; i++) if (!iwl_secao_eh_paging(&fw, i)) dma_liberar(&d_sec[i]);
    dma_liberar(&d_iml);

    if (ax210() && (inf.alive.sku[0] | inf.alive.sku[1] | inf.alive.sku[2])) {
        inf.passo = "PNVM (timbre)";
        klog("[IWL] AX210: sin cargar el PNVM todavia; se pide al firmware que siga sin el\n");
        if (!trava()) { *motivo = "sin acceso a la MAC (PNVM)"; return -1; }
        umac_wr(IWL_PRPH_DOORBELL_ISR6, IWL_DOORBELL_ISR6_PNVM);
        ok = esperar(&v_pnvm, 2000);
        destrava();
        if (!ok) { if (v_sw_err) erro_fw_mostrar(); *motivo = "el firmware no confirmo el PNVM en 2 s"; return -1; }
    }

    inf.passo = "INIT_EXTENDED_CFG";
    uint8_t c4[4];
    iwl_p32(c4, IWL_INIT_NVM);
    int rr = cmd_enviar(IWL_INIT_EXT_CFG, c4, 4, 1000);
    if (rr < 0) { if (v_sw_err) erro_fw_mostrar(); *motivo = rr == -2 ? "el firmware rechazo INIT_EXTENDED_CFG" : "sin respuesta a INIT_EXTENDED_CFG"; return -1; }
    inf.passo = "NVM_ACCESS_COMPLETE";
    iwl_p32(c4, 0);
    rr = cmd_enviar(IWL_NVM_ACCESS_DONE, c4, 4, 1000);
    if (rr < 0) { if (v_sw_err) erro_fw_mostrar(); *motivo = "sin respuesta a NVM_ACCESS_COMPLETE"; return -1; }
    inf.passo = "esperar INIT_COMPLETE";
    if (!esperar(&v_init, 2000)) { if (v_sw_err) erro_fw_mostrar(); *motivo = "sin INIT_COMPLETE en 2 s (calibracion)"; return -1; }
    klog("[IWL] INIT_COMPLETE: calibracion inicial hecha\n");

    inf.passo = "NVM_GET_INFO";
    rr = cmd_enviar(IWL_NVM_GET_INFO, c4, 4, 1000);
    if (rr < 0) { if (v_sw_err) erro_fw_mostrar(); *motivo = "sin respuesta a NVM_GET_INFO"; return -1; }
    if (!iwl_nvm_ler(resp, nresp, fw.api_nvm_v4, &inf.nvm)) {
        klog("[IWL] NVM_GET_INFO de %u bytes (se esperaban %u)\n", nresp, fw.api_nvm_v4 ? IWL_NVM_V4_TAM : IWL_NVM_V3_TAM);
        *motivo = "respuesta de NVM_GET_INFO de tamano inesperado";
        return -1;
    }
    inf.passo = "MAC (CSR)";
    if (!trava()) { *motivo = "sin acceso a la MAC (direccion)"; return -1; }
    iwl_mac_de_csr(rd(inf.var.mac_csr + 0x08), rd(inf.var.mac_csr + 0x0c), inf.mac);
    bool strap = iwl_mac_valida(inf.mac);
    if (!strap) iwl_mac_de_csr(rd(inf.var.mac_csr + 0x00), rd(inf.var.mac_csr + 0x04), inf.mac);
    destrava();
    if (!iwl_mac_valida(inf.mac)) { *motivo = "la tarjeta no tiene una direccion MAC valida"; return -1; }
    klog("[IWL] NVM v%x: MAC %02x:%02x:%02x:%02x:%02x:%02x (%s), bandas%s%s, %s%s%s, antenas TX %x RX %x, LAR %s, %u canales\n",
         inf.nvm.versao, inf.mac[0], inf.mac[1], inf.mac[2], inf.mac[3], inf.mac[4], inf.mac[5], strap ? "strap" : "OTP",
         (inf.nvm.sku & IWL_SKU_24) ? " 2,4" : "", (inf.nvm.sku & IWL_SKU_52) ? " 5" : "", (inf.nvm.sku & IWL_SKU_11N) ? "11n" : "",
         (inf.nvm.sku & IWL_SKU_11AC) ? " 11ac" : "", (inf.nvm.sku & IWL_SKU_11AX) ? " 11ax" : "", inf.nvm.tx, inf.nvm.rx,
         inf.nvm.lar ? "si" : "no", inf.nvm.canais);
    return 0;
}

/* Fase B, primera parte (iwx_init_hw): lo que el firmware necesita antes de buscar. Las que no son imprescindibles
 * (energía, filtro de balizas) solo dejan aviso si fallan. */
static int iniciar_b(const char **motivo)
{
    uint8_t b[64];
    int r;
    inf.passo = "TX_ANT_CONFIGURATION";
    uint32_t ant = (fw.phy_sku >> 16) & 0xf;   /* FW_PHY_CFG_TX_CHAIN, recortado por la NVM (iwx_fw_valid_tx_ant) */
    if (inf.nvm.tx & 0xf) ant &= inf.nvm.tx;
    if (!ant) ant = inf.nvm.tx & 0xf ? inf.nvm.tx & 0xf : 1;
    iwl_p32(b, ant);
    if ((r = cmd_enviar(IWL_TX_ANT_CFG, b, 4, 1000)) < 0) { *motivo = "el firmware no acepta TX_ANT_CONFIGURATION"; return -1; }
    inf.passo = "BT_CONFIG";
    iwl_p32(b, IWL_BT_COEX_WIFI); iwl_p32(b + 4, 0);
    if ((r = cmd_enviar(IWL_BT_CONFIG, b, 8, 1000)) < 0) { *motivo = "el firmware no acepta BT_CONFIG"; return -1; }
    inf.passo = "SOC_CONFIGURATION";
    /* VER_2 (CNVi): el retraso de LTR en los bits 2-3 (como Linux; iwx lo enmascara sin desplazar y le queda 0);
     * VER_1 (PCIe): «discreta». */
    iwl_p32(b, inf.var.integrada ? IWL_SOC_LTR_200 << 2 : IWL_SOC_DISCRETA);
    iwl_p32(b + 4, inf.var.integrada ? IWL_SOC_LATENCIA_CNVI : 0);
    if ((r = cmd_enviar(IWL_SOC_CONFIG, b, 8, 1000)) < 0) { *motivo = "el firmware no acepta SOC_CONFIGURATION"; return -1; }
    if (iwl_fw_capa(&fw, IWL_CAPA_DQA)) {
        inf.passo = "DQA_ENABLE";
        iwl_p32(b, 0);   /* la cola de órdenes es la 0 */
        if ((r = cmd_enviar(IWL_DQA_ENABLE, b, 4, 1000)) < 0) { *motivo = "el firmware no acepta DQA_ENABLE"; return -1; }
    }
    inf.passo = "POWER_TABLE";
    memset(b, 0, 4);   /* sin ahorro de energía (CAM) */
    if (cmd_enviar(IWL_POWER_TABLE, b, 4, 1000) < 0) klog("[IWL] aviso: POWER_TABLE sin respuesta (se sigue)\n");
    if (inf.nvm.lar && fw.capa_lar) {   /* LAR: el país «ZZ» (mundo); la respuesta trae los canales permitidos */
        inf.passo = "MCC_UPDATE";
        memset(b, 0, IWL_MCC_TAM);
        iwl_p16(b, ('Z' << 8) | 'Z');
        b[2] = (iwl_fw_api(&fw, IWL_API_MCC_ORIGEM) || iwl_fw_capa(&fw, IWL_CAPA_MULTI_MCC)) ? IWL_MCC_SOURCE_ATUAL : 0;
        /* 28 bytes (LAR_UPDATE_MCC_CMD_API_S_VER_2). Si el firmware la rechaza se sigue: queda el regulatorio por
         * omisión de la NVM (la búsqueda es pasiva). Probado: con 32 bytes la rechazaba en la AX201 (U7411). */
        r = cmd_enviar(IWL_MCC_UPDATE, b, IWL_MCC_TAM, 1000);
        if (r < 0) {
            klog("[IWL] aviso: MCC_UPDATE %s (version de la orden %u, de la respuesta %u): se sigue sin LAR\n",
                 r == -2 ? "rechazada" : "sin respuesta", fw.mcc_cmd_ver, fw.mcc_notif_ver);
            if (v_sw_err || v_hw_err || v_sumiu) { if (v_sw_err) erro_fw_mostrar(); *motivo = "la tarjeta falló en MCC_UPDATE"; return -1; }
        } else if (nresp >= 20)
            klog("[IWL] LAR: pais %c%c, estado %u, %u canales (respuesta v%u)\n", resp[5], resp[4], iwl_le32(resp), iwl_le32(resp + 16), fw.mcc_notif_ver);
    }
    inf.passo = "SCAN_CFG";
    memset(b, 0, 12);   /* v5: sin estación de difusión */
    iwl_p32(b + 4, ant);
    iwl_p32(b + 8, inf.nvm.rx & 0xf ? inf.nvm.rx & 0xf : ant);
    if ((r = cmd_enviar(IWL_SCAN_CFG, b, 12, 1000)) < 0) { *motivo = "el firmware no acepta SCAN_CFG"; return -1; }
    inf.passo = "BEACON_FILTER (apagado)";
    memset(b, 0, 60);
    if (cmd_enviar(IWL_BEACON_FILTER, b, 60, 1000) < 0) klog("[IWL] aviso: el filtro de balizas no se pudo apagar (se sigue)\n");
    klog("[IWL] fase B: firmware listo para buscar (antenas TX %x, DQA %s, LAR %s)\n", ant, iwl_fw_capa(&fw, IWL_CAPA_DQA) ? "si" : "no",
         inf.nvm.lar && fw.capa_lar ? "si" : "no");
    return 0;
}

static bool encendida;   /* fase A (y B) hechas y la tarjeta sigue en marcha */

void iwl_parar(void)
{
    const char *p = inf.passo;
    if (hw_tocado) parar();   /* reinicio de la tarjeta: el firmware deja de correr y de hacer DMA */
    if (bus_master) pci_escreve32(&inf.pci, 0x04, (pci_le32(&inf.pci, 0x04) & ~0x4u) & 0xffffu);   /* y sin bus master */
    inf.passo = p;
    if (hw_tocado) klog("[IWL] tarjeta parada (reinicio, sin bus master); memoria liberada\n");
    dma_tudo_liberar();
    hw_tocado = bus_master = encendida = false;
    fila1 = ctx_phy = ctx_mac = ctx_bind = ctx_sta = assoc_feita = false;
    cb_busca = 0;
    cb_rx = 0;
}

int iwl_iniciar(bool com_busca, const char **motivo)
{
    if (!inf.achada && !iwl_procurar()) { *motivo = "no hay ninguna Intel iwlwifi en el PCI"; return -1; }
    if (encendida) iwl_parar();
    inf.arrancou = false;
    hw_tocado = bus_master = false;
    uint8_t *bin = (uint8_t *)0;
    int r = fase_a(motivo, &bin);
    if (bin) kfree(bin);
    if (r == 0) {
        inf.arrancou = true;
        klog("[IWL] fase A: bien (%s, firmware %s)\n", inf.var.nome, inf.fw_versao);
        if (com_busca && iniciar_b(motivo) < 0) r = -1;
    }
    if (r < 0 || !com_busca) {
        const char *p = inf.passo;
        iwl_parar();
        if (r < 0) { klog("[IWL] fase %c: FALLO en «%s»: %s\n", inf.arrancou ? 'B' : 'A', p, *motivo); return -1; }
        return 0;
    }
    encendida = true;
    return 0;
}

int iwl_fase_a(const char **motivo) { return iwl_iniciar(false, motivo); }

/* Fase B: búsqueda pasiva (no se manda nada al aire) de los canales válidos de la NVM; cada baliza o respuesta llega
 * a «cb» con su canal y su señal. Bloquea hasta SCAN_COMPLETE (o 15 s). Devuelve las tramas recibidas o -1. */
int iwl_buscar(iwl_quadro_t cb, const char **motivo)
{
    if (!encendida) { *motivo = "la tarjeta no está encendida"; return -1; }
    static uint8_t cmd[IWL_SCAN_TAM];
    uint8_t canais[IWL_SC_MAX_CANAIS];
    uint32_t nc = iwl_canais_busca(&inf.nvm, canais, IWL_SC_MAX_CANAIS);
    if (!nc) { *motivo = "la NVM no da ningún canal válido"; return -1; }
    iwl_scan_montar(cmd, canais, nc, iwl_fw_api(&fw, IWL_API_SCAN_EXT_CHAN), inf.mac);
    cb_busca = cb;
    v_busca_fim = false;
    n_quadros = n_descartados = n_iter = 0;
    inf.passo = "SCAN_REQ_UMAC";
    int r = cmd_enviar(IWL_SCAN_REQ_UMAC, cmd, IWL_SCAN_TAM, 1000);
    if (r < 0) {
        cb_busca = 0;
        if (v_sw_err) erro_fw_mostrar();
        *motivo = r == -2 ? "el firmware rechazó la búsqueda" : "sin respuesta a la búsqueda";
        return -1;
    }
    bool ok = esperar(&v_busca_fim, 15000);
    cb_busca = 0;
    klog("[IWL] busqueda de %u canales: %u tramas, %u descartadas, %u pases%s\n", nc, n_quadros, n_descartados, n_iter,
         ok ? "" : v_sw_err ? " (ERROR DEL FIRMWARE)" : " (sin SCAN_COMPLETE en 15 s)");
    if (!ok) {
        if (v_sw_err || v_hw_err || v_sumiu) { if (v_sw_err) erro_fw_mostrar(); *motivo = "la tarjeta falló durante la búsqueda"; iwl_parar(); return -1; }
    }
    return (int)n_quadros;
}

/* ------------------------------------------------------------ fase C: conectar (iwx_auth, iwx_run, iwx_tx) */


static int cmd_estado(uint32_t id, const uint8_t *b, uint32_t n, const char *nome, uint32_t ok_mask, uint32_t ok_val)
{
    int r = cmd_enviar(id, b, (uint16_t)n, 1000);
    if (r < 0) { klog("[IWL] %s: %s\n", nome, r == -2 ? "rechazada" : "sin respuesta"); if (v_sw_err) erro_fw_mostrar(); return -1; }
    if (ok_mask && (nresp < 4 || (iwl_le32(resp) & ok_mask) != ok_val)) {
        klog("[IWL] %s: estado %08x\n", nome, nresp >= 4 ? iwl_le32(resp) : 0xffffffffu);
        return -1;
    }
    return 0;
}

static bool fila1_alocar(void)
{
    if (!d_tfd1.fis && !dma_alocar(&d_tfd1, IWL_TX_N * IWL_TFD_TAM)) return false;
    if (!d_bc1.fis && !dma_alocar(&d_bc1, PAGINA)) return false;
    for (uint32_t i = 0; i < IWL_TX_N / 2; i++) {
        if (txb[i]) continue;
        txb[i] = memfisica_alocar();
        if (!txb[i]) return false;
    }
    return true;
}

/* Deshace lo que haya hecho iwl_preparar (en orden inverso); los fallos solo se anotan. */
void iwl_desassociar(void)
{
    uint8_t b[160];
    if (!encendida) return;
    if (fila1) { iwl_fila_montar(b, false, 0, 0); cmd_enviar(IWL_SCD_QUEUE_CFG, b, 24, 1000); fila1 = false; }
    if (ctx_sta) { memset(b, 0, 4); cmd_enviar(IWL_REMOVE_STA, b, 4, 1000); ctx_sta = false; }
    if (ctx_bind) { iwl_binding_montar(b, IWL_ACAO_REMOVE, 0); cmd_enviar(IWL_BINDING, b, 28, 1000); ctx_bind = false; }
    if (ctx_mac) { iwl_mac_montar(b, IWL_ACAO_REMOVE, inf.mac, c_bssid, c_canal, false, 0, 0, false, false); cmd_enviar(IWL_MAC_CONTEXT, b, 148, 1000); ctx_mac = false; }
    if (ctx_phy) { uint32_t n = iwl_phy_montar(b, IWL_ACAO_REMOVE, c_canal, iwl_fw_capa(&fw, IWL_CAPA_UHB), fw.rlc_ver == 2, 1); cmd_enviar(IWL_PHY_CONTEXT, b, (uint16_t)n, 1000); ctx_phy = false; }
    assoc_feita = false;
}

/* Antes de autenticarse (iwx_auth): PHY en el canal del punto de acceso, MAC, binding, la estación del AP, la cola 1
 * y la protección de la sesión (que el firmware no se vaya de canal mientras se asocia). */
int iwl_preparar(const uint8_t bssid[6], uint8_t canal, uint16_t intervalo, const char **motivo)
{
    if (!encendida) { *motivo = "la tarjeta no está encendida"; return -1; }
    iwl_desassociar();
    if (!fila1_alocar()) { *motivo = "sin memoria para la cola de envío"; return -1; }
    memcpy(c_bssid, bssid, 6);
    c_canal = canal;
    uint8_t rx_ant = (uint8_t)(inf.nvm.rx & 0xf ? inf.nvm.rx & 0xf : 1);
    uint8_t b[160];
    uint32_t n = iwl_phy_montar(b, IWL_ACAO_ADD, canal, iwl_fw_capa(&fw, IWL_CAPA_UHB), fw.rlc_ver == 2, rx_ant);
    if (cmd_estado(IWL_PHY_CONTEXT, b, n, "PHY_CONTEXT", 0, 0) < 0) { *motivo = "el firmware no acepta PHY_CONTEXT"; return -1; }
    ctx_phy = true;
    if (fw.rlc_ver == 2) {
        iwl_rlc_montar(b, rx_ant);
        if (cmd_estado(IWL_RLC_CONFIG, b, 32, "RLC_CONFIG", 0, 0) < 0) { *motivo = "el firmware no acepta RLC_CONFIG"; iwl_desassociar(); return -1; }
    }
    iwl_mac_montar(b, IWL_ACAO_ADD, inf.mac, bssid, canal, false, 0, intervalo, false, false);
    if (cmd_estado(IWL_MAC_CONTEXT, b, 148, "MAC_CONTEXT", 0, 0) < 0) { *motivo = "el firmware no acepta MAC_CONTEXT"; iwl_desassociar(); return -1; }
    ctx_mac = true;
    iwl_binding_montar(b, IWL_ACAO_ADD, (canal > 14 && iwl_fw_capa(&fw, IWL_CAPA_CDB)) ? 1 : 0);
    if (cmd_estado(IWL_BINDING, b, 28, "BINDING", 0xffffffffu, 0) < 0) { *motivo = "el firmware no acepta BINDING"; iwl_desassociar(); return -1; }
    ctx_bind = true;
    iwl_sta_montar(b, false, bssid);
    if (cmd_estado(IWL_ADD_STA, b, 48, "ADD_STA", 0xff, 1) < 0) { *motivo = "el firmware no acepta ADD_STA"; iwl_desassociar(); return -1; }
    ctx_sta = true;
    memset((void *)d_tfd1.fis, 0, IWL_TX_N * IWL_TFD_TAM);
    memset((void *)d_bc1.fis, 0, PAGINA);
    tx1_cur = tx1_hw = tx1_tail = 0;
    iwl_fila_montar(b, true, d_bc1.fis, d_tfd1.fis);
    if (cmd_estado(IWL_SCD_QUEUE_CFG, b, 24, "SCD_QUEUE_CFG", 0, 0) < 0 || nresp < 8 || iwl_le16(resp) != IWL_TXQ_DADOS || iwl_le16(resp + 4) != 0) {
        klog("[IWL] la cola de envío no quedó como la 1 (respuesta %u bytes: cola %u, puntero %u)\n", nresp, nresp >= 2 ? iwl_le16(resp) : 0,
             nresp >= 6 ? iwl_le16(resp + 4) : 0);
        *motivo = "el firmware no dio la cola de envío";
        iwl_desassociar();
        return -1;
    }
    fila1 = true;
    iwl_sessao_montar(b, IWL_ACAO_ADD, intervalo ? (uint32_t)intervalo * 9 : 900);
    if (cmd_estado(IWL_SESSION_PROT, b, 24, "SESSION_PROTECTION", 0, 0) < 0) klog("[IWL] aviso: sin protección de sesión (se sigue)\n");
    tx_falhas = tx_ok = tx_cheia = 0;
    klog("[IWL] fase C: lista para autenticarse con %02x:%02x:%02x:%02x:%02x:%02x en el canal %u (PHY, MAC, binding, estación, cola 1)\n",
         bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5], canal);
    return 0;
}

/* Tras la respuesta de asociación (iwx_run): la estación y la MAC con el AID, «smart FIFO», multidifusión. */
int iwl_associado(uint16_t aid, uint16_t intervalo, bool pre_curto, bool slot_curto)
{
    if (!ctx_sta) return -1;
    uint8_t b[160];
    iwl_sta_montar(b, true, c_bssid);
    if (cmd_estado(IWL_ADD_STA, b, 48, "ADD_STA (modificar)", 0xff, 1) < 0) return -1;
    iwl_mac_montar(b, IWL_ACAO_MODIFY, inf.mac, c_bssid, c_canal, true, aid, intervalo, pre_curto, slot_curto);
    if (cmd_estado(IWL_MAC_CONTEXT, b, 148, "MAC_CONTEXT (asociada)", 0, 0) < 0) return -1;
    if (!iwl_fw_api(&fw, IWL_API_SF_OFFLOAD)) { iwl_sf_montar(b); cmd_estado(IWL_SF_CFG, b, 92, "SF_CFG", 0, 0); }
    iwl_mcast_montar(b, c_bssid);
    cmd_estado(IWL_MCAST_FILTER, b, 12, "MCAST_FILTER", 0, 0);
    assoc_feita = true;
    klog("[IWL] fase C: asociada (AID %u)\n", aid & 0x3fff);
    return 0;
}

/* La tasa la lleva el firmware (TLC): HT con los MCS del punto de acceso, o las legadas. */
int iwl_taxa(bool ht, uint8_t mcs)
{
    if (!ctx_sta) return -1;
    uint8_t b[32];
    iwl_tlc_montar(b, ht, mcs, c_canal);
    int r = cmd_estado(IWL_TLC_CONFIG, b, 28, "TLC_CONFIG", 0, 0);
    if (r == 0) klog("[IWL] tasa: el firmware la elige (%s)\n", ht ? "HT, MCS 0-7 a 20 MHz" : "legadas");
    return r;
}

static void tx_resposta(const iwl_pacote_t *p)
{
    if (p->ndados < 48) return;
    uint32_t nf = p->dados[0] ? p->dados[0] : 1;
    uint16_t st = iwl_le16(p->dados + 40);
    if ((st & 0xff) == 1 || (st & 0xff) == 2) tx_ok++;
    else if (tx_falhas++ < 8) klog("[IWL] envío fallido: estado %04x (reintentos %u)\n", st, p->dados[3]);
    if (40 + 4 * nf + 4 <= p->ndados) {
        uint32_t ssn = iwl_le32(p->dados + 40 + 4 * nf);
        if (ssn < inf.var.max_tfd) tx1_tail = ssn % IWL_TX_N;   /* hasta aquí (sin incluir) ya se puede reutilizar */
    }
}

/* Una trama 802.11 por la cola 1. gestao: tasa fija baja; eapol: prioridad alta. 0 = encolada; <0 = no. */
int iwl_enviar(const uint8_t *q, uint32_t n, bool gestao, bool eapol)
{
    if (!fila1 || n < 24 || n > 2300) return -1;
    atender();
    if ((tx1_cur + 1) % IWL_TX_N == tx1_tail) { tx_cheia++; return -1; }
    uint32_t idx = tx1_cur;
    uint8_t *buf = (uint8_t *)(txb[idx / 2] + (idx & 1) * 2048);
    uint32_t h;
    uint32_t ncmd = iwl_tx_montar(buf, (uint8_t)idx, q, n, gestao, eapol, c_canal, &h);
    uint32_t ncorpo = n - h;
    if (ncmd + ncorpo > 2048) return -1;
    memcpy(buf + ncmd, q + h, ncorpo);
    uint32_t nt = iwl_tfd_tx((uint8_t *)d_tfd1.fis + idx * IWL_TFD_TAM, (uint32_t)(uintptr_t)buf, ncmd, (uint32_t)(uintptr_t)(buf + ncmd), ncorpo);
    iwl_p16((uint8_t *)d_bc1.fis + 2 * idx, iwl_bc_ent(n, nt));
    barreira();
    tx1_cur = (tx1_cur + 1) % IWL_TX_N;
    tx1_hw = (tx1_hw + 1) % inf.var.max_tfd;
    wr(IWL_HBUS_TARG_WRPTR, (IWL_TXQ_DADOS << 16) | tx1_hw);
    return 0;
}

/* Lo que haya llegado: cada trama 802.11 a «cb». Devuelve las tramas entregadas. */
int iwl_receber(iwl_quadro_t cb)
{
    if (!encendida) return 0;
    uint32_t antes = n_quadros;
    cb_rx = cb;
    atender();
    cb_rx = 0;
    if (v_sw_err || v_hw_err || v_sumiu) return -1;
    return (int)(n_quadros - antes);
}

void iwl_contadores(uint32_t *ok, uint32_t *falhas, uint32_t *cheia) { *ok = tx_ok; *falhas = tx_falhas; *cheia = tx_cheia; }

/* Mientras está encendida, atender la cola (tramas que lleguen fuera de una búsqueda se descartan). */
void iwl_atender(void) { if (encendida) atender(); }

/* ------------------------------------------------------------ sonda de la fase 2 (D516, apagada) */

static uint32_t srd(uint32_t off) { return *(volatile uint32_t *)(iwl_regs + off); }
static void swr(uint32_t off, uint32_t v) { *(volatile uint32_t *)(iwl_regs + off) = v; }

int wifi_iwlwifi_sondar(const pci_disp_t *d, const char **motivo)
{
    uint32_t cmd = pci_le32(d, 0x04);
    if (!(cmd & 0x2)) { *motivo = "la memoria del dispositivo no esta habilitada (no se toca)"; return -1; }
    uint32_t bar = pci_le32(d, 0x10);
    if (bar & 1) { *motivo = "la BAR0 no es de memoria"; return -1; }
    fis_t fis = bar & ~0xfu;
    if ((bar & 6) == 4) fis |= (fis_t)pci_le32(d, 0x14) << 32;
    if (!fis) { *motivo = "la BIOS no asigno la BAR0"; return -1; }
    if (!iwl_regs) iwl_regs = (volatile uint8_t *)janela_mapear_tipo(fis, IWL_SONDA_BYTES, PG_PCD | PG_PWT);
    if (!iwl_regs) { *motivo = "no se pudo mapear la BAR0"; return -1; }

    /* 1. el PCI pide la tarjeta y la tarjeta debe confirmarlo */
    swr(IWL_CSR_HW_IF_CONFIG, srd(IWL_CSR_HW_IF_CONFIG) | IWL_HW_IF_PCI_OWN_SET);
    uint32_t i = 0;
    while (!(srd(IWL_CSR_HW_IF_CONFIG) & IWL_HW_IF_PCI_OWN_SET) && ++i < IWL_ESPERA) ;
    if (!(srd(IWL_CSR_HW_IF_CONFIG) & IWL_HW_IF_PCI_OWN_SET)) { *motivo = "la tarjeta no confirma PCI_OWN"; return -2; }

    /* 2. despertar la MAC y esperar el reloj */
    swr(IWL_CSR_GP_CNTRL, srd(IWL_CSR_GP_CNTRL) | IWL_GP_MAC_ACCESS_REQ);
    i = 0;
    while (((srd(IWL_CSR_GP_CNTRL) & (IWL_GP_MAC_CLOCK_READY | IWL_GP_GOING_TO_SLEEP)) != IWL_GP_MAC_CLOCK_READY) && ++i < IWL_ESPERA) ;
    uint32_t gp = srd(IWL_CSR_GP_CNTRL);
    if ((gp & (IWL_GP_MAC_CLOCK_READY | IWL_GP_GOING_TO_SLEEP)) != IWL_GP_MAC_CLOCK_READY) {
        swr(IWL_CSR_GP_CNTRL, srd(IWL_CSR_GP_CNTRL) & ~IWL_GP_MAC_ACCESS_REQ);
        *motivo = "la MAC no despierta (reloj no listo)";
        return -3;
    }

    /* 3. identificacion */
    uint32_t rev = srd(IWL_CSR_HW_REV), rf = srd(IWL_CSR_HW_RF_ID);
    iwl_rev_t r = iwl_decodificar_rev(rev);
    iwl_rf_t f = iwl_decodificar_rf(rf);
    klog("[IWL] MAC %04x paso %u guion %u: %s; radio %03x (%s) paso %u guion %u variante %u\n",
         r.tipo, r.paso, r.guion, iwl_nome_mac(r.tipo), f.tipo, iwl_nome_rf(f.tipo), f.paso, f.guion, f.variante);

    /* 4. soltar la MAC (como iwlwifi al terminar de leer) */
    swr(IWL_CSR_GP_CNTRL, srd(IWL_CSR_GP_CNTRL) & ~IWL_GP_MAC_ACCESS_REQ);
    return 0;
}
