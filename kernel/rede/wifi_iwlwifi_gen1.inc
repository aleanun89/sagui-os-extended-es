// SPDX-License-Identifier: GPL-2.0-or-later
/* wifi_iwlwifi_gen1.inc - Intel 7265/7265D (familia 7000, iwlmvm con transporte PCIe «gen1»), D612.
 * EXPERIMENTAL, sin probar en hardware. Se incluye desde wifi_iwlwifi.c (comparte sus registros, esperas, el «nic
 * lock», la memoria DMA y el estado de la conexión); solo se usa si la variante es IWL_FAM_7000.
 *
 * Secuencia (iwm(4) de OpenBSD, ISC, contrastada con pcie/trans.c, pcie/tx.c, pcie/rx.c y mvm/fw.c de Linux; el
 * código es propio):
 *   start_hw:  preparar (NIC_READY), reinicio, apm_init con lo de la 7000 (L0S, reloj del DMA en la APMG, L1 activo).
 *   imagen:    nic_init (alimentación VMAIN, HW_IF_CONFIG, RX legada, TX: «keep warm», anillos, SCD apagado), las
 *              secciones de la imagen por el canal de servicio del FH (trozos de 128 KB; LMPM_CHICK para la SRAM
 *              extendida), CSR_RESET = 0, ALIVE (v3; v1/v2 también) y post_alive (contexto del SCD en la SRAM, cola de órdenes 0).
 *   fase A:    imagen INIT: BT_CONFIG, la NVM por NVM_ACCESS (secciones HW y SW), SF «INIT_OFF», TX_ANT,
 *              PHY_CONFIGURATION e INIT_COMPLETE con las notificaciones de calibración (la «base de datos» PHY).
 *   fase B:    parar, start_hw, imagen normal: TX_ANT, PHY_DB, PHY_CONFIGURATION, BT_CONFIG, DQA, estación auxiliar
 *              (cola 1), PHY_CONTEXT, energía, MCC (si LAR), cola de datos 5 y el filtro de balizas apagado.
 *              Búsqueda LMAC pasiva (SCAN_OFFLOAD_REQUEST).
 *   fase C/D:  PHY (canal del AP), MAC, BINDING, ADD_STA, TIME_EVENT; tras asociarse, ADD_STA, MAC asociada, SF,
 *              multidifusión, MAC_PM y TIME_QUOTA. TX con tasa fija (sin LQ_CMD) y CCMP por software (wifi.c).
 * CSR_INT_MASK sigue a 0: todo por sondeo con plazos medidos. */

#define G1_N 256u   /* anillos de RX y de TX de la familia (IWM_RX_RING_COUNT, IWM_TX_RING_COUNT) */

static uint32_t g1_scd_base;            /* base del planificador en la SRAM (ALIVE / SCD_SRAM_BASE) */
static uint32_t g1_aux_cur;             /* cola 1: no se manda nada por ella (la búsqueda es pasiva) */
static iwl_phydb_t g1_phydb;
static iwl_g1_phy_t g1_phy;             /* el último REPLY_RX_PHY: va antes de cada REPLY_RX_MPDU */
static uint8_t g1_cmd_cod;              /* código de la orden que espera respuesta */
static bool g1_te_ativo;
static uint32_t g1_te_uid;
static uint32_t g1_ms_carga, g1_trozos;
static uint8_t g1_nvm_hw[IWL_G1_NVM_SEC_MAX], g1_nvm_sw[IWL_G1_NVM_SEC_MAX];
static bool g1_taxa_dita;
static bool g1_lq;                  /* D612: LQ_CMD aceptada: los datos van con la tabla de la estación */
static int8_t g1_lq_ht = -1;        /* la última tabla mandada (HT o no); -1: ninguna */
static bool g1_lq_permitida = true; /* «iwlwifi_lq 0» en wifi-desempenho.conf: la tasa fija de antes */
static uint32_t g1_lq_tab[16];      /* las 16 tasas de la tabla mandada */
static uint32_t g1_taxa_tx, g1_taxa_rx;   /* rate_n_flags del último dato enviado bien y del último recibido (0: ninguno) */

static uint64_t g1_ms_desde(uint64_t t0)
{
    uint64_t mhz = tsc_us();
    return mhz ? (tsc() - t0) / (mhz * 1000) : 0;
}

/* ------------------------------------------------------------ memoria */

static bool g1_dma(void)
{
    if (!dma_alocar(&d_tfd, G1_N * IWL_G1_TFD_TAM) || !dma_alocar(&d_cmd, G1_N * IWL_CMD_SLOT) || !dma_alocar(&d_rxl, PAGINA) ||
        !dma_alocar(&d_rxe, PAGINA) || !dma_alocar(&d_grande, 2 * PAGINA) || !dma_alocar(&d_kw, PAGINA) ||
        !dma_alocar(&d_sched, IWL_G1_N_FILAS_SCD * IWL_G1_BC_TAM) || !dma_alocar(&d_fwbuf, IWL_G1_CHUNK_MAX) ||
        !dma_alocar(&d_tfd_aux, G1_N * IWL_G1_TFD_TAM) || !dma_alocar(&d_tfd1, G1_N * IWL_G1_TFD_TAM))
        return false;
    for (uint32_t i = 0; i < G1_N; i++) {
        rxb[i] = memfisica_alocar();
        if (!rxb[i]) return false;
        memset((void *)rxb[i], 0, IWL_RBUF);
        iwl_p32((uint8_t *)rxb[i], IWL_RX_INVALIDO);
        iwl_p32((uint8_t *)d_rxl.fis + 4 * i, rxb[i] >> 8);   /* descriptor legado: la dirección >> 8 */
    }
    for (uint32_t i = 0; i < G1_N / 2; i++) {
        txb[i] = memfisica_alocar();
        if (!txb[i]) return false;
    }
    return true;
}

/* Los anillos en software a cero (iwm_reset_rx_ring, iwm_reset_tx_ring): tras parar o antes de otra imagen. */
static void g1_aneis_zerar(void)
{
    if (d_rxe.fis) memset((void *)d_rxe.fis, 0, PAGINA);
    for (uint32_t i = 0; i < G1_N; i++) if (rxb[i]) iwl_p32((uint8_t *)rxb[i], IWL_RX_INVALIDO);
    dma_t *v[] = { &d_tfd, &d_tfd_aux, &d_tfd1, &d_sched };   /* tras un fallo a medias de g1_dma puede faltar alguno */
    for (uint32_t i = 0; i < sizeof v / sizeof v[0]; i++) if (v[i]->fis) memset((void *)v[i]->fis, 0, v[i]->pags * PAGINA);
    rx_cur = tx_cur = tx_hw = 0;
    tx1_cur = tx1_hw = tx1_tail = 0;
    g1_aux_cur = 0;
}

static uint32_t g1_anel(uint32_t q)
{
    return q == IWL_G1_FILA_CMD ? d_tfd.fis : q == IWL_G1_FILA_AUX ? d_tfd_aux.fis : q == IWL_G1_FILA_DADOS ? d_tfd1.fis : 0;
}

/* SRAM de la tarjeta por HBUS (iwm_write_mem): con el «nic lock»; la dirección avanza sola. */
static bool g1_mem_wr(uint32_t a, uint32_t v, uint32_t n)
{
    if (!trava()) return false;
    wr(IWL_HBUS_TARG_MEM_WADDR, a);
    for (uint32_t i = 0; i < n; i++) wr(IWL_HBUS_TARG_MEM_WDAT, v);
    destrava();
    return true;
}

/* ------------------------------------------------------------ arranque y parada */

static bool g1_apm_init(void)
{
    setb(IWL_CSR_GIO_CHICKEN, IWL_G1_GIO_CHICKEN_DIS_L0S_TIMER);   /* solo la 7000 (NMI de algunas placas) */
    if (!apm_init()) return false;
    if (!trava()) return false;
    prph_wr(IWL_G1_APMG_CLK_EN, IWL_G1_APMG_DMA_CLK);              /* reloj del DMA */
    esperar_us(20);
    prph_wr(IWL_G1_APMG_PCIDEV_STT, prph_rd(IWL_G1_APMG_PCIDEV_STT) | IWL_G1_APMG_L1_ACT_DIS);   /* L1 activo fuera */
    prph_wr(IWL_G1_APMG_RTC_INT_STT, IWL_G1_APMG_RTC_RFKILL);     /* borrar el aviso de rfkill de la APMG */
    destrava();
    return true;
}

static int g1_start_hw(const char **motivo)
{
    inf.passo = "preparar (NIC_READY)";
    if (!preparar()) { *motivo = "la tarjeta no confirma NIC_READY (otro dueño o apagada)"; return -1; }
    inf.passo = "reinicio";
    sw_reset();
    inf.passo = "apm_init (7000)";
    if (!g1_apm_init()) { *motivo = "el reloj de la MAC no se estabiliza (apm_init)"; return -1; }
    setb(IWL_CSR_GP_CNTRL, IWL_GP_RFKILL_WAKE_L1A);
    inf.rfkill = !(rd(IWL_CSR_GP_CNTRL) & IWL_GP_HW_RF_KILL_SW);
    klog("[IWL] 7265: hardware listo (GP_CNTRL %08x, HW_IF_CONFIG %08x); interruptor de radio %s\n", rd(IWL_CSR_GP_CNTRL),
         rd(IWL_CSR_HW_IF_CONFIG), inf.rfkill ? "APAGADO (la NVM se lee igual)" : "encendido");
    return 0;
}

/* iwm_stop_device de la 7000. Deja la memoria DMA (la usa la imagen siguiente); iwl_parar la libera. */
static void g1_parar(void)
{
    ints_apagar();
    if (trava()) {
        prph_wr(IWL_G1_SCD_TXFACT, 0);
        for (uint32_t c = 0; c < IWL_G1_FH_N_CANAIS; c++) {
            wr(IWL_G1_FH_TCSR_CONFIG(c), 0);
            for (int k = 0; k < 200; k++) {
                if (rd(IWL_G1_FH_TSSR_STATUS) & ((1u << c) << 16)) break;
                esperar_us(20);
            }
        }
        wr(IWL_G1_FH_TCSR_CONFIG(IWL_G1_FH_CANAL_SRVC), 0);   /* el canal de servicio (carga del firmware), por si quedó a medias */
        wr(IWL_G1_FH_RCSR_CONFIG, 0);
        for (int k = 0; k < 1000; k++) {
            if (rd(IWL_G1_FH_RSSR_STATUS) & IWL_G1_FH_RSSR_IDLE) break;
            esperar_us(10);
        }
        prph_wr(IWL_G1_APMG_CLK_DIS, IWL_G1_APMG_DMA_CLK);   /* reloj del DMA fuera */
        destrava();
        esperar_us(5);
    }
    g1_aneis_zerar();
    clrb(IWL_CSR_GP_CNTRL, IWL_GP_MAC_ACCESS_REQ);
    travas = 0;
    apm_stop();
    sw_reset();
    ints_apagar();
    fila1 = ctx_phy = ctx_mac = ctx_bind = ctx_sta = assoc_feita = false;
    g1_te_ativo = false;
}

/* RX legada (iwm_nic_rx_init): anillo de 256 descriptores, estado en d_rxe, búferes de 4 KB. */
static bool g1_rx_init(void)
{
    if (!trava()) return false;
    wr(IWL_G1_FH_RCSR_CONFIG, 0);
    for (int k = 0; k < 1000; k++) {
        if (rd(IWL_G1_FH_RSSR_STATUS) & IWL_G1_FH_RSSR_IDLE) break;
        esperar_us(10);
    }
    wr(IWL_G1_FH_RCSR_RBDCB_WPTR, 0);
    wr(IWL_G1_FH_RCSR_FLUSH_RB, 0);
    wr(IWL_G1_FH_RSCSR_RDPTR, 0);
    wr(IWL_G1_FH_RSCSR_WPTR, 0);
    wr(IWL_G1_FH_RSCSR_RBDCB_BASE, d_rxl.fis >> 8);
    wr(IWL_G1_FH_RSCSR_STTS_WPTR, d_rxe.fis >> 4);
    wr(IWL_G1_FH_RCSR_CONFIG, IWL_G1_RX_CONFIG);
    *(volatile uint8_t *)(regs + IWL_CSR_INT_COALESCING) = IWL_HOST_INT_TIMEOUT_DEF;
    destrava();
    wr(IWL_G1_FH_RSCSR_WPTR, 8);   /* «8 tras preparar los 8 primeros» (iwm) */
    return true;
}

/* TX (iwm_nic_tx_init): planificador parado, página «keep warm», la base de cada anillo. */
static bool g1_tx_init(void)
{
    if (!trava()) return false;
    prph_wr(IWL_G1_SCD_TXFACT, 0);
    wr(IWL_G1_FH_KW_MEM_ADDR, d_kw.fis >> 4);
    for (uint32_t q = 0; q < IWL_G1_N_FILAS; q++) wr(IWL_G1_FH_CBBC(q), g1_anel(q) >> 8);
    prph_wr(IWL_G1_SCD_GP_CTRL, prph_rd(IWL_G1_SCD_GP_CTRL) | IWL_G1_SCD_GP_AUTO_31);
    destrava();
    return true;
}

/* Un trozo de firmware por el canal de servicio 9 del FH (iwm_firmware_load_chunk). Espera el fin del DMA (bit FH_TX
 * de CSR_INT o FH_INT_STATUS), como mucho 1 s. */
static bool g1_trozo(uint32_t dst, const uint8_t *src, uint32_t len)
{
    memcpy((void *)d_fwbuf.fis, src, len);
    barreira();
    wr(IWL_CSR_INT, IWL_G1_INT_FH_TX);
    wr(IWL_CSR_FH_INT_STATUS, IWL_G1_FH_INT_TX_MASK);
    if (!trava()) return false;
    uint32_t c = IWL_G1_FH_CANAL_SRVC;
    wr(IWL_G1_FH_TCSR_CONFIG(c), 0);   /* pausa */
    wr(IWL_G1_FH_SRVC_SRAM_ADDR, dst);
    wr(IWL_G1_FH_TFDIB_CTRL0(c), d_fwbuf.fis);
    wr(IWL_G1_FH_TFDIB_CTRL1(c), len);   /* bits altos de la dirección (28-31) a 0: memoria baja */
    wr(IWL_G1_FH_TCSR_BUF_STS(c), IWL_G1_BUF_STS_VALIDO);
    wr(IWL_G1_FH_TCSR_CONFIG(c), IWL_G1_TCSR_ENABLE | IWL_G1_TCSR_ENDTFD_IRQ);
    destrava();
    g1_trozos++;
    for (uint32_t us = 0; us < 1000000; us += 10) {
        uint32_t r = rd(IWL_CSR_INT), f = rd(IWL_CSR_FH_INT_STATUS);
        if (r == 0xffffffffu) { v_sumiu = true; return false; }
        if ((r & IWL_G1_INT_FH_TX) || (f & IWL_G1_FH_INT_TX_MASK)) {
            wr(IWL_CSR_INT, IWL_G1_INT_FH_TX);
            wr(IWL_CSR_FH_INT_STATUS, IWL_G1_FH_INT_TX_MASK);
            return true;
        }
        esperar_us(10);
    }
    klog("[IWL] 7265: el trozo de firmware a %08x (%u bytes) no termina en 1 s: CSR_INT %08x FH_INT %08x TCSR9 %08x TSSR %08x\n", dst, len,
         rd(IWL_CSR_INT), rd(IWL_CSR_FH_INT_STATUS), rd(IWL_G1_FH_TCSR_CONFIG(c)), rd(IWL_G1_FH_TSSR_STATUS));
    /* El canal 9 no está entre los que para g1_parar (0-7): pausarlo aquí para que no siga leyendo d_fwbuf, que
     * iwl_parar libera después. */
    if (trava()) { wr(IWL_G1_FH_TCSR_CONFIG(c), 0); destrava(); }
    return false;
}

/* Cola del planificador «a mano» (iwm_enable_ac_txq): la de órdenes. */
static bool g1_fila_scd(uint32_t q, uint32_t fifo)
{
    if (!trava()) return false;
    wr(IWL_HBUS_TARG_WRPTR, q << 8);   /* con la MAC despierta, como iwm (el que llama tiene el «nic lock») */
    prph_wr(IWL_G1_SCD_STATUS(q), 1u << 19);   /* SCD_ACT_EN, todavía inactiva */
    prph_wr(IWL_G1_SCD_AGGR_SEL, prph_rd(IWL_G1_SCD_AGGR_SEL) & ~(1u << q));
    prph_wr(IWL_G1_SCD_RDPTR(q), 0);
    destrava();
    if (!g1_mem_wr(g1_scd_base + IWL_G1_SCD_CTX_INI + 8 * q, 0, 1)) return false;
    if (!g1_mem_wr(g1_scd_base + IWL_G1_SCD_CTX_INI + 8 * q + 4, (IWL_G1_FRAME_LIMIT & 0x7fu) | ((IWL_G1_FRAME_LIMIT << 16) & 0x7f0000u), 1))
        return false;
    if (!trava()) return false;
    prph_wr(IWL_G1_SCD_STATUS(q), (1u << 3) | fifo | (1u << 4) | 0x017f0000u);   /* activa, FIFO, WSL */
    if (q == IWL_G1_FILA_CMD) prph_wr(IWL_G1_SCD_EN_CTRL, prph_rd(IWL_G1_SCD_EN_CTRL) | (1u << q));
    destrava();
    return true;
}

/* iwm_post_alive: el contexto del planificador, la cola de órdenes, los 8 canales de DMA de TX y L1 activo. */
static int g1_pos_alive(const char **motivo)
{
    inf.passo = "post_alive (planificador)";
    if (!trava()) { *motivo = "sin acceso a la MAC tras ALIVE"; return -1; }
    uint32_t base = prph_rd(IWL_G1_SCD_SRAM_BASE);
    destrava();
    if (base != g1_scd_base) klog("[IWL] 7265: base del planificador: ALIVE %08x, SCD_SRAM_BASE %08x (se usa la segunda)\n", g1_scd_base, base);
    g1_scd_base = base;
    if (!g1_mem_wr(base + IWL_G1_SCD_CTX_INI, 0, (IWL_G1_SCD_TRANS_FIM - IWL_G1_SCD_CTX_INI) / 4)) { *motivo = "sin acceso a la SRAM (planificador)"; return -1; }
    if (!trava()) { *motivo = "sin acceso a la MAC (planificador)"; return -1; }
    prph_wr(IWL_G1_SCD_DRAM_BASE, d_sched.fis >> 10);
    prph_wr(IWL_G1_SCD_CHAINEXT_EN, 0);
    destrava();
    if (!g1_fila_scd(IWL_G1_FILA_CMD, IWL_G1_FIFO_CMD)) { *motivo = "no se pudo activar la cola de órdenes"; return -1; }
    if (!trava()) { *motivo = "sin acceso a la MAC (DMA de TX)"; return -1; }
    prph_wr(IWL_G1_SCD_TXFACT, 0xff);
    for (uint32_t c = 0; c < IWL_G1_FH_N_CANAIS; c++) wr(IWL_G1_FH_TCSR_CONFIG(c), IWL_G1_TCSR_ENABLE | IWL_G1_TCSR_CREDIT_ENABLE);
    setb(IWL_G1_FH_TX_CHICKEN, 0x2u);   /* SCD_AUTO_RETRY_EN */
    prph_wr(IWL_G1_APMG_PCIDEV_STT, prph_rd(IWL_G1_APMG_PCIDEV_STT) & ~IWL_G1_APMG_L1_ACT_DIS);
    destrava();
    tx_cur = 0;
    return 0;
}

/* iwm_start_fw + iwm_load_firmware_7000 + espera de ALIVE + post_alive. «init»: la imagen INIT; si no, la normal. */
static int g1_imagem(const uint8_t *bin, bool init, const char **motivo)
{
    const iwl_secao_t *s = init ? fw.sec_init : fw.sec;
    uint32_t ns = init ? fw.n_init : fw.n_lmac;
    inf.passo = "nic_init (7000)";
    if (!preparar()) { *motivo = "la tarjeta no confirma NIC_READY"; return -1; }
    wr(IWL_CSR_INT, 0xffffffffu);
    ints_apagar();
    wr(IWL_CSR_UCODE_GP1_CLR, IWL_GP1_SW_BIT_RFKILL);
    wr(IWL_CSR_UCODE_GP1_CLR, IWL_GP1_CMD_BLOCKED);
    wr(IWL_CSR_INT, 0xffffffffu);
    if (!g1_apm_init()) { *motivo = "el reloj de la MAC no se estabiliza (nic_init)"; return -1; }
    if (prph_bits(IWL_G1_APMG_PS_CTRL, 0, IWL_G1_APMG_PWR_SRC_MSK) < 0) { *motivo = "sin acceso a la MAC (APMG)"; return -1; }   /* VMAIN */
    wr(IWL_CSR_HW_IF_CONFIG, iwl_g1_nic_config(rd(IWL_CSR_HW_IF_CONFIG), inf.hw_rev, fw.phy_sku));
    if (prph_bits(IWL_G1_APMG_PS_CTRL, IWL_G1_APMG_EARLY_PWR_OFF, 0) < 0) { *motivo = "sin acceso a la MAC (APMG)"; return -1; }
    g1_aneis_zerar();
    if (!g1_rx_init() || !g1_tx_init()) { *motivo = "sin acceso a la MAC (anillos)"; return -1; }
    setb(IWL_CSR_SHADOW_CTRL, 0x800fffffu);
    wr(IWL_CSR_UCODE_GP1_CLR, IWL_GP1_SW_BIT_RFKILL);
    v_alive = v_init = v_cmd = v_sw_err = v_hw_err = v_sumiu = false;
    memset(&inf.alive, 0, sizeof inf.alive);

    inf.passo = init ? "cargar la imagen INIT (FH)" : "cargar la imagen normal (FH)";
    uint64_t t0 = tsc();
    g1_trozos = 0;
    for (uint32_t i = 0; i < ns; i++) {
        for (uint32_t off = 0; off < s[i].tam; off += IWL_G1_CHUNK_MAX) {
            uint32_t a = s[i].devoff + off, n = s[i].tam - off < IWL_G1_CHUNK_MAX ? s[i].tam - off : IWL_G1_CHUNK_MAX;
            bool ext = a >= IWL_G1_SRAM_EXT_INI && a <= IWL_G1_SRAM_EXT_FIM;
            if (ext && prph_bits(IWL_G1_LMPM_CHICK, IWL_G1_LMPM_EXT_ADDR, 0) < 0) { *motivo = "sin acceso a la MAC (LMPM_CHICK)"; return -1; }
            bool ok = g1_trozo(a, bin + s[i].ini + off, n);
            if (ext) prph_bits(IWL_G1_LMPM_CHICK, 0, IWL_G1_LMPM_EXT_ADDR);
            if (!ok) { *motivo = "el DMA del firmware no termina (canal de servicio del FH)"; return -1; }
        }
    }
    g1_ms_carga = (uint32_t)g1_ms_desde(t0);
    klog("[IWL] 7265: imagen %s cargada: %u secciones, %u trozos en %u ms\n", init ? "INIT" : "normal", ns, g1_trozos, g1_ms_carga);
    wr(IWL_CSR_RESET, 0);   /* soltar la CPU de la tarjeta */

    inf.passo = init ? "esperar ALIVE (INIT)" : "esperar ALIVE (normal)";
    t0 = tsc();
    bool ok = esperar(&v_alive, 1000);
    inf.ms_alive = (uint32_t)g1_ms_desde(t0);
    if (!ok || inf.alive.estado != IWL_ALIVE_OK) {
        klog("[IWL] 7265: sin ALIVE bueno tras %u ms: CSR_INT %08x GP_CNTRL %08x RESET %08x RX %u/%u%s%s%s, estado %04x\n", inf.ms_alive,
             rd(IWL_CSR_INT), rd(IWL_CSR_GP_CNTRL), rd(IWL_CSR_RESET), rx_cur, *(volatile uint16_t *)d_rxe.fis & 0xfffu,
             v_sw_err ? ", ERROR DEL FIRMWARE" : "", v_hw_err ? ", ERROR DEL HARDWARE" : "", v_sumiu ? ", LA TARJETA NO RESPONDE" : "",
             inf.alive.estado);
        if (v_sw_err) erro_fw_mostrar();
        *motivo = v_alive ? "ALIVE con estado de error" : v_sw_err ? "el firmware falló al arrancar" : "el firmware no respondió (sin ALIVE en 1 s)";
        return -1;
    }
    klog("[IWL] 7265: ALIVE (%s) en %u ms: LMAC %u.%u, tabla de error %08x, planificador %08x\n", init ? "INIT" : "normal", inf.ms_alive,
         inf.alive.lmac_maior, inf.alive.lmac_menor, inf.alive.lmac_err, g1_scd_base);
    return g1_pos_alive(motivo);
}

/* ------------------------------------------------------------ órdenes y recepción */

/* iwm_send_cmd síncrono por la cola 0: un TB con la cabecera (corta en el grupo 0) y los datos; la 7000 quiere el «nic
 * lock» mientras haya una orden en vuelo (apmg_wake_up_wa). */
static int g1_cmd_enviar(uint32_t id, const void *dados, uint16_t n, uint32_t ms)
{
    uint32_t idx = tx_cur;
    uint32_t cab = (id >> 8) & 0xffu ? 8u : 4u;
    uint32_t fis = d_cmd.fis + idx * IWL_CMD_SLOT;
    if (n + cab > IWL_CMD_SLOT) {
        if (n + cab > 4095u || n + cab > d_grande.pags * PAGINA) return -1;   /* longitud del TB: 12 bits */
        fis = d_grande.fis;
    }
    uint32_t total = iwl_g1_cmd_montar((uint8_t *)fis, id, (uint8_t)idx, IWL_G1_FILA_CMD, dados, n);
    iwl_g1_tfd_cmd((uint8_t *)d_tfd.fis + idx * IWL_G1_TFD_TAM, fis, total);
    if (!trava()) return -1;
    v_cmd = v_cmd_falhou = false;
    re_novo = false;
    nresp = 0;
    g1_cmd_cod = (uint8_t)id;
    cmd_idx = (int)idx;
    barreira();
    tx_cur = (tx_cur + 1) % G1_N;
    wr(IWL_HBUS_TARG_WRPTR, (IWL_G1_FILA_CMD << 8) | tx_cur);
    bool ok = esperar(&v_cmd, ms);
    cmd_idx = -1;
    destrava();
    return !ok ? -1 : v_cmd_falhou ? -2 : 0;
}

/* Una orden con su comprobación: si falla, qué se mandó, la respuesta y el REPLY_ERROR. ok_mask = 0: sin mirar el
 * estado de la respuesta. 0 = bien. */
static int g1_ordem(const char *nome, uint32_t id, const uint8_t *b, uint32_t n, uint32_t ok_mask, uint32_t ok_val)
{
    int r = cmd_enviar(id, b, (uint16_t)n, 1000);
    uint32_t est = nresp >= 4 ? iwl_le32(resp) : 0xffffffffu;
    if (r == 0 && (!ok_mask || (nresp >= 4 && (est & ok_mask) == ok_val))) return 0;
    klog("[IWL] 7265: %s (%02x:%02x, %u bytes): %s\n", nome, (id >> 8) & 0xff, id & 0xff, n,
         r == -2 ? "RECHAZADA" : r == -1 ? "SIN RESPUESTA en 1 s" : "estado inesperado");
    if (r == 0) klog("[IWL]   estado %08x (se esperaba %08x con la máscara %08x)\n", est, ok_val, ok_mask);
    klog("[IWL]   respuesta %u bytes: %02x %02x %02x %02x %02x %02x %02x %02x; enviado: %02x %02x %02x %02x %02x %02x %02x %02x\n", nresp,
         nresp > 0 ? resp[0] : 0, nresp > 1 ? resp[1] : 0, nresp > 2 ? resp[2] : 0, nresp > 3 ? resp[3] : 0, nresp > 4 ? resp[4] : 0,
         nresp > 5 ? resp[5] : 0, nresp > 6 ? resp[6] : 0, nresp > 7 ? resp[7] : 0, n > 0 ? b[0] : 0, n > 1 ? b[1] : 0, n > 2 ? b[2] : 0,
         n > 3 ? b[3] : 0, n > 4 ? b[4] : 0, n > 5 ? b[5] : 0, n > 6 ? b[6] : 0, n > 7 ? b[7] : 0);
    if (re_novo) klog("[IWL]   REPLY_ERROR: tipo %08x, orden %02x, secuencia %04x, servicio %08x\n", re_tipo, re_cmd, re_seq, re_servico);
    if (v_sw_err) { klog("[IWL]   el firmware ha caído (SW_ERR)\n"); erro_fw_mostrar(); }
    return -1;
}

static void g1_quadro(const iwl_pacote_t *p)
{
    uint32_t n = iwl_g1_mpdu_ler(p->dados, p->ndados);
    if (!n) { n_descartados++; return; }
    const uint8_t *q = p->dados + 4;
    n_quadros++;
    int dbm = g1_phy.valida ? g1_phy.dbm : -100;
    uint8_t canal = g1_phy.valida && g1_phy.canal ? g1_phy.canal : c_canal;
    if (ctx_mac && n >= 24 && q[0] == 0x80 && !memcmp(q + 16, c_bssid, 6)) {   /* baliza de nuestro AP */
        iwl_dtim_t d;
        if (iwl_baliza_tim(q, n, &d.tsf, &d.contador, &d.periodo)) { d.gp2 = g1_phy.gp2; c_dtim = d; }
    }
    if (g1_phy.valida && n >= 24 && (q[0] & 0x0c) == 0x08) g1_taxa_rx = g1_phy.taxa;   /* D612: la de los datos */
    iwl_rep_quadro(&rep, cb_atual(), q, n, false, 0, dbm, canal);   /* la 7000 no rellena la cabecera en la RX legada */
}

static void g1_tx_resposta(const iwl_pacote_t *p)
{
    uint16_t st = iwl_g1_tx_estado(p->dados, p->ndados);
    if ((st & 0xff) == 1 || (st & 0xff) == 2) {
        tx_ok++;
        /* D612: la tasa de los datos (con la tabla o a la fija de 12 Mb/s); la gestión, a la mínima, no cuenta */
        uint32_t ini = p->ndados >= 8 ? iwl_le32(p->dados + 4) : 0;
        if (ini && (g1_lq ? ini == g1_lq_tab[0] : ini == iwl_g1_taxa(false, 5)))
            g1_taxa_tx = iwl_g1_taxa_final(ini, p->dados[3], g1_lq_tab, g1_lq);
    } else if (tx_falhas++ < 8) klog("[IWL] 7265: envío fallido: estado %04x (reintentos %u)\n", st, p->ndados > 3 ? p->dados[3] : 0);
    if (reg_detalhe && tx_ok + tx_falhas <= 16)
        klog("[IWL] 7265: respuesta de TX: estado %04x, hueco %u, reintentos %u, tasa %08x\n", st, p->idx, p->ndados > 3 ? p->dados[3] : 0,
             p->ndados >= 8 ? iwl_le32(p->dados + 4) : 0);
    tx1_tail = (uint32_t)(p->idx + 1) % G1_N;   /* sin agregación: una trama por respuesta */
}

static void g1_tratar(const iwl_pacote_t *p)
{
    uint8_t cod = (uint8_t)p->id;
    uint32_t grp = p->id >> 8;
    bool notif = (p->qid & 0x80) != 0;
    if (!notif && (p->qid & 0x7f) == IWL_G1_FILA_CMD && cmd_idx >= 0 && p->idx == (uint8_t)cmd_idx && cod == g1_cmd_cod) {
        nresp = p->ndados < sizeof resp ? p->ndados : sizeof resp;
        memcpy(resp, p->dados, nresp);
        v_cmd_falhou = (p->grupo & IWL_CMD_FALHOU) != 0;
        v_cmd = true;
        return;
    }
    if (grp > IWL_GRUPO_LONGO) { if (n_notif++ < 16) klog("[IWL] 7265: aviso %04x (qid %02x) sin atender\n", p->id, p->qid); return; }
    switch (cod) {
    case IWL_G1_RX_PHY: iwl_g1_phy_ler(p->dados, p->ndados, &g1_phy); return;
    case 0xc1: g1_quadro(p); return;                                  /* REPLY_RX_MPDU */
    case 0x01:                                                        /* ALIVE */
        if (!iwl_g1_alive_ler(p->dados, p->ndados, &inf.alive, &g1_scd_base))
            klog("[IWL] 7265: ALIVE de %u bytes (se esperaban %u, %u o %u: v3, v2 o v1)\n", p->ndados, IWL_G1_ALIVE_V3, IWL_G1_ALIVE_V2, IWL_G1_ALIVE_V1);
        v_alive = true;
        return;
    case 0x04: v_init = true; return;                                 /* INIT_COMPLETE */
    case IWL_G1_CALIB_PHY_DB:
        if (!iwl_phydb_guardar(&g1_phydb, p->dados, p->ndados) && g1_phydb.perdidas + g1_phydb.invalidas <= 4)
            klog("[IWL] 7265: calibración de %u bytes no guardada (tipo %u)\n", p->ndados, p->ndados >= 2 ? iwl_le16(p->dados) : 0);
        return;
    case IWL_G1_SCAN_FIM:
        if (p->ndados >= 4) klog("[IWL] 7265: búsqueda terminada: estado %u, iteración %u\n", p->dados[2], p->dados[1]);
        v_busca_fim = true;
        return;
    case IWL_G1_SCAN_ITER:
        n_iter++;
        if (p->ndados >= 2) klog("[IWL] 7265: pase de búsqueda: %u canales, estado %u\n", p->dados[0], p->dados[1]);
        return;
    case IWL_TX_CMD:
        if (!notif && (p->qid & 0x7f) == IWL_G1_FILA_DADOS) g1_tx_resposta(p);
        return;
    case 0x02:                                                        /* REPLY_ERROR */
        n_erro_fw++;
        if (p->ndados >= 12) {
            re_tipo = iwl_le32(p->dados); re_cmd = p->dados[4]; re_seq = iwl_le16(p->dados + 6); re_servico = iwl_le32(p->dados + 8);
            re_novo = true;
        }
        klog("[IWL] 7265: REPLY_ERROR del firmware (%u bytes)\n", p->ndados);
        return;
    case 0x2a:                                                        /* TIME_EVENT_NOTIFICATION */
        if (reg_detalhe && p->ndados >= 20) klog("[IWL] 7265: aviso de TIME_EVENT: acción %08x, estado %08x\n", iwl_le32(p->dados + 16), iwl_le32(p->dados + 12));
        return;
    case 0x9d: case 0xa2: case 0xc9: case 0xdd: case 0xce: case 0xcc: case 0xc5: case 0x6e:   /* estadísticas, balizas perdidas, MCC, temperatura, BT */
        return;
    default:
        if (n_notif++ < 16) klog("[IWL] 7265: aviso %04x (qid %02x idx %u, %u bytes) sin atender\n", p->id, p->qid, p->idx, p->ndados);
    }
}

/* Reentrada (revisión de D612, como el fallo de la AX201 en el U7411): g1_tratar entrega la trama a wifi.c en el
 * nivel de fuera, y esa entrega puede mandar algo (g1_enviar o una orden), que vuelve a atender la cola. Antes el
 * nivel anidado empezaba por el MISMO búfer que el de fuera aún leía (rx_cur no había avanzado): la misma trama o
 * respuesta se trataba dos veces, rx_cur acababa por delante del «hw» del nivel de fuera (que entonces daba la vuelta
 * entera al anillo) y el puntero de escritura podía devolver a la tarjeta el búfer que se estaba leyendo. Ahora:
 * rx_cur avanza ANTES de leer el búfer, «hw» se vuelve a leer en cada vuelta, y el búfer que lee un nivel de fuera
 * (g1_rx_ocupado) no se devuelve a la tarjeta hasta que ese nivel termina. */
static int g1_rx_ocupado = -1;

static void g1_rx_atender(void)
{
    bool leu = false;
    for (uint32_t k = 0; k < G1_N; k++) {
        __asm__ volatile("" ::: "memory");
        uint32_t hw = *(volatile uint16_t *)d_rxe.fis & 0xfffu & (G1_N - 1);   /* closed_rb_num */
        if (rx_cur == hw) break;
        uint32_t i = rx_cur;
        rx_cur = (i + 1) % G1_N;   /* antes de tratar: un nivel anidado sigue por el siguiente */
        int antes = g1_rx_ocupado;
        if (antes < 0) g1_rx_ocupado = (int)i;
        uint8_t *b = (uint8_t *)rxb[i];
        uint32_t off = 0;
        iwl_pacote_t p;
        while ((off = iwl_pacote_ler(b, IWL_RBUF, off, &p)) != 0) g1_tratar(&p);
        iwl_p32(b, IWL_RX_INVALIDO);   /* ya visto: si la tarjeta lo devuelve sin escribir, no se lee dos veces */
        g1_rx_ocupado = antes;
        leu = true;
    }
    if (!leu) return;
    /* Libres para la tarjeta: hasta el anterior al primero que sigue en uso (el del nivel de fuera o rx_cur). */
    uint32_t lim = g1_rx_ocupado >= 0 ? (uint32_t)g1_rx_ocupado : rx_cur;
    wr(IWL_G1_FH_RSCSR_WPTR, ((lim + G1_N - 1) % G1_N) & ~7u);
}

static void g1_atender_dentro(void)
{
    uint32_t r = rd(IWL_CSR_INT);
    if (r == 0xffffffffu || (r & 0xfffffff0u) == 0xa5a5a5a0u) { v_sumiu = true; return; }
    if (r) {
        wr(IWL_CSR_INT, r);
        if (r & (IWL_INT_FH_RX | IWL_INT_SW_RX)) wr(IWL_CSR_FH_INT_STATUS, IWL_FH_INT_RX_MASK);
        if (r & IWL_G1_INT_FH_TX) wr(IWL_CSR_FH_INT_STATUS, IWL_G1_FH_INT_TX_MASK);
        if (r & IWL_INT_SW_ERR) v_sw_err = true;
        if (r & IWL_INT_HW_ERR) v_hw_err = true;
        if (r & IWL_INT_RF_KILL) inf.rfkill = !(rd(IWL_CSR_GP_CNTRL) & IWL_GP_HW_RF_KILL_SW);
    }
    g1_rx_atender();
}

/* ------------------------------------------------------------ fase A: imagen INIT */

static int g1_nvm_secao(uint16_t secao, uint8_t *buf, uint32_t max, uint32_t *len)
{
    uint8_t b[8];
    *len = 0;
    for (uint32_t k = 0; k <= max / IWL_G1_NVM_TROZO; k++) {
        iwl_g1_nvm_pedido(b, secao, (uint16_t)*len, IWL_G1_NVM_TROZO);
        int r = cmd_enviar(IWL_G1_NVM_ACCESS, b, 8, 1000);
        const uint8_t *d;
        uint16_t l;
        if (r < 0 || iwl_g1_nvm_resposta(resp, nresp, (uint16_t)*len, IWL_G1_NVM_TROZO, &d, &l) < 0) {
            klog("[IWL] 7265: NVM sección %u desde %u: %s (respuesta %u bytes, estado %04x)\n", secao, *len,
                 r == -2 ? "rechazada" : r == -1 ? "sin respuesta" : "respuesta inválida", nresp, nresp >= 8 ? iwl_le16(resp + 6) : 0);
            return -1;
        }
        if (*len + l > max) return -1;
        memcpy(buf + *len, d, l);
        *len += l;
        if (l < IWL_G1_NVM_TROZO) return 0;
    }
    return -1;
}

static uint32_t g1_ant_tx(void)
{
    uint32_t ant = (fw.phy_sku >> 16) & 0xf;   /* FW_PHY_CFG_TX_CHAIN, recortado por la NVM */
    if (inf.nvm.tx & 0xf) ant &= inf.nvm.tx;
    return ant ? ant : 1;
}

static uint8_t g1_ant_rx(void)
{
    uint32_t ant = (fw.phy_sku >> 20) & 0xf;
    if (inf.nvm.rx & 0xf) ant &= inf.nvm.rx;
    return (uint8_t)(ant ? ant : 1);
}

static int g1_bt(void)
{
    uint8_t b[8];
    iwl_p32(b, IWL_BT_COEX_WIFI);
    iwl_p32(b + 4, 1u << 4);   /* BT_COEX_HIGH_BAND_RET (iwm_send_bt_init_conf) */
    return g1_ordem("BT_CONFIG", IWL_BT_CONFIG, b, 8, 0, 0);
}

static int g1_fase_a(const uint8_t *bin, const char **motivo)
{
    if (!iwl_fw_capa(&fw, IWL_CAPA_DQA)) {   /* sin DQA las órdenes van por la cola 9 (iwm): aquí todo es DQA (0, 1, 5) */
        *motivo = "el firmware no tiene DQA (colas antiguas): no se toca la tarjeta";
        return -1;
    }
    inf.passo = "memoria DMA";
    if (!g1_dma()) { *motivo = "sin memoria para las colas (unos 1,6 MB por debajo de 4 GB)"; return -1; }
    hw_tocado = true;
    if (g1_start_hw(motivo) < 0) return -1;
    iwl_phydb_limpar(&g1_phydb);
    n_notif = n_erro_fw = 0;
    if (g1_imagem(bin, true, motivo) < 0) return -1;
    if (!trava()) { *motivo = "sin acceso a la MAC"; return -1; }   /* se mantiene despierta mientras corre (iwm) */

    inf.passo = "BT_CONFIG (INIT)";
    if (g1_bt() < 0) { *motivo = "el firmware no acepta BT_CONFIG"; return -1; }
    inf.passo = "NVM_ACCESS";
    uint32_t nhw = 0, nsw = 0;
    if (g1_nvm_secao(IWL_G1_NVM_SEC_HW, g1_nvm_hw, sizeof g1_nvm_hw, &nhw) < 0 ||
        g1_nvm_secao(IWL_G1_NVM_SEC_SW, g1_nvm_sw, sizeof g1_nvm_sw, &nsw) < 0) {
        if (v_sw_err) erro_fw_mostrar();
        *motivo = "no se pudo leer la NVM (NVM_ACCESS)";
        return -1;
    }
    if (!iwl_g1_nvm_analisar(g1_nvm_hw, nhw, g1_nvm_sw, nsw, &inf.nvm, inf.mac)) {
        klog("[IWL] 7265: NVM corta: HW %u bytes, SW %u bytes\n", nhw, nsw);
        *motivo = "la NVM no tiene lo que se esperaba";
        return -1;
    }
    if (!iwl_mac_valida(inf.mac)) { *motivo = "la NVM no tiene una dirección MAC válida"; return -1; }
    klog("[IWL] NVM v%x (7265: HW %u bytes, SW %u bytes): MAC %02x:%02x:%02x:%02x:%02x:%02x, bandas%s%s, %s%s, antenas TX %x RX %x, %u canales\n",
         inf.nvm.versao, nhw, nsw, inf.mac[0], inf.mac[1], inf.mac[2], inf.mac[3], inf.mac[4], inf.mac[5],
         (inf.nvm.sku & IWL_SKU_24) ? " 2,4" : "", (inf.nvm.sku & IWL_SKU_52) ? " 5" : "", (inf.nvm.sku & IWL_SKU_11N) ? "11n" : "",
         (inf.nvm.sku & IWL_SKU_11AC) ? " 11ac" : "", inf.nvm.tx, inf.nvm.rx, inf.nvm.canais);

    uint8_t b[96];
    inf.passo = "SF_CFG (INIT_OFF)";
    uint32_t n = iwl_g1_sf_init_off(b);
    if (g1_ordem("SF_CFG (INIT_OFF)", IWL_SF_CFG, b, n, 0, 0) < 0) klog("[IWL] 7265: aviso: SF_CFG no aceptada (se sigue)\n");
    inf.passo = "TX_ANT_CONFIGURATION (INIT)";
    iwl_p32(b, g1_ant_tx());
    if (g1_ordem("TX_ANT_CONFIGURATION", IWL_TX_ANT_CFG, b, 4, 0, 0) < 0) { *motivo = "el firmware no acepta TX_ANT_CONFIGURATION"; return -1; }
    inf.passo = "PHY_CONFIGURATION (INIT)";
    n = iwl_g1_phy_cfg_montar(b, &fw, 1);
    if (g1_ordem("PHY_CONFIGURATION", IWL_G1_PHY_CFG, b, n, 0, 0) < 0) { *motivo = "el firmware no acepta PHY_CONFIGURATION"; return -1; }
    inf.passo = "esperar INIT_COMPLETE (calibración)";
    uint64_t t0 = tsc();
    if (!esperar(&v_init, 2000)) { if (v_sw_err) erro_fw_mostrar(); *motivo = "sin INIT_COMPLETE en 2 s (calibración)"; return -1; }
    klog("[IWL] 7265: INIT_COMPLETE en %u ms: %u calibraciones guardadas (%u bytes; CFG %s, NCH %s, PAPD %s, TXP %s), %u perdidas, %u inválidas\n",
         (uint32_t)g1_ms_desde(t0), g1_phydb.n, g1_phydb.usado, iwl_phydb_tem(&g1_phydb, IWL_G1_PHYDB_CFG) ? "sí" : "no",
         iwl_phydb_tem(&g1_phydb, IWL_G1_PHYDB_NCH) ? "sí" : "no", iwl_phydb_tem(&g1_phydb, IWL_G1_PHYDB_PAPD) ? "sí" : "no",
         iwl_phydb_tem(&g1_phydb, IWL_G1_PHYDB_TXP) ? "sí" : "no", g1_phydb.perdidas, g1_phydb.invalidas);
    if (!g1_phydb.n) { *motivo = "la imagen INIT no mandó ninguna calibración"; return -1; }
    return 0;
}

/* ------------------------------------------------------------ fase B: imagen normal */

static int g1_fila_ativar(uint8_t sta, uint8_t tid, uint8_t fila, uint8_t fifo, const char *nome)
{
    uint8_t b[12];
    if (!trava()) return -1;
    wr(IWL_HBUS_TARG_WRPTR, (uint32_t)fila << 8);   /* SSN 0, puntero 0 (iwm_enable_txq) */
    iwl_g1_fila_montar(b, sta, tid, fila, true, fifo);
    int r = g1_ordem(nome, IWL_SCD_QUEUE_CFG, b, 12, 0, 0);
    destrava();
    return r;
}

static int g1_iniciar_b(const uint8_t *bin, const char **motivo)
{
    uint8_t b[96];
    static uint8_t pdb[4 + IWL_G1_PHYDB_BYTES];
    inf.passo = "parar la imagen INIT";
    g1_parar();
    if (g1_start_hw(motivo) < 0) return -1;
    if (g1_imagem(bin, false, motivo) < 0) return -1;
    if (!trava()) { *motivo = "sin acceso a la MAC"; return -1; }

    inf.passo = "TX_ANT_CONFIGURATION";
    iwl_p32(b, g1_ant_tx());
    if (g1_ordem("TX_ANT_CONFIGURATION", IWL_TX_ANT_CFG, b, 4, 0, 0) < 0) { *motivo = "el firmware no acepta TX_ANT_CONFIGURATION"; return -1; }
    inf.passo = "PHY_DB";
    uint32_t mandadas = 0;
    for (uint32_t k = 0; k < IWL_G1_PHYDB_N; k++) {
        int i = iwl_phydb_ordem(&g1_phydb, k);
        if (i < 0) break;
        const iwl_phydb_ent_t *e = &g1_phydb.e[i];
        if (e->tam + 4 + 4 > 4095u) { klog("[IWL] 7265: calibración tipo %u de %u bytes: no cabe en un TB, no se manda\n", e->tipo, e->tam); continue; }
        iwl_p16(pdb, e->tipo);
        iwl_p16(pdb + 2, (uint16_t)e->tam);
        memcpy(pdb + 4, g1_phydb.buf + e->ini, e->tam);
        if (g1_ordem("PHY_DB", IWL_G1_PHY_DB, pdb, 4 + e->tam, 0, 0) < 0) {
            if (v_sw_err || v_hw_err || v_sumiu) { *motivo = "la tarjeta falló al recibir la calibración (PHY_DB)"; return -1; }
            klog("[IWL] 7265: aviso: PHY_DB tipo %u grupo %u sin respuesta (iwm la manda asíncrona; se sigue)\n", e->tipo, e->grupo);
        }
        mandadas++;
    }
    klog("[IWL] 7265: %u calibraciones devueltas al firmware (PHY_DB)\n", mandadas);
    inf.passo = "PHY_CONFIGURATION";
    uint32_t n = iwl_g1_phy_cfg_montar(b, &fw, 0);
    if (g1_ordem("PHY_CONFIGURATION", IWL_G1_PHY_CFG, b, n, 0, 0) < 0) { *motivo = "el firmware no acepta PHY_CONFIGURATION"; return -1; }
    inf.passo = "BT_CONFIG";
    if (g1_bt() < 0) { *motivo = "el firmware no acepta BT_CONFIG"; return -1; }
    bool dqa = iwl_fw_capa(&fw, IWL_CAPA_DQA);
    if (dqa) {
        inf.passo = "DQA_ENABLE";
        iwl_p32(b, IWL_G1_FILA_CMD);
        if (g1_ordem("DQA_ENABLE", IWL_DQA_ENABLE, b, 4, 0, 0) < 0) { *motivo = "el firmware no acepta DQA_ENABLE"; return -1; }
    }
    inf.passo = "estación auxiliar (cola 1)";
    if (g1_fila_ativar(IWL_G1_STA_AUX, 8, IWL_G1_FILA_AUX, IWL_G1_FIFO_MCAST, "SCD_QUEUE_CFG (cola 1, auxiliar)") < 0) {
        *motivo = "el firmware no acepta la cola auxiliar";
        return -1;
    }
    bool tipo = iwl_fw_api(&fw, IWL_G1_API_STA_TYPE);
    n = iwl_g1_sta_montar(b, false, IWL_G1_STA_AUX, IWL_G1_MAC_AUX, 0, 1u << IWL_G1_FILA_AUX, 0xffff, tipo, 4 /* STA_AUX_ACTIVITY */);
    memset(b + 24, 0, 4);   /* como iwm: la auxiliar sin máscara de banderas */
    if (g1_ordem("ADD_STA (auxiliar)", IWL_ADD_STA, b, n, 0xff, 1) < 0) { *motivo = "el firmware no acepta la estación auxiliar"; return -1; }
    inf.passo = "PHY_CONTEXT";
    n = iwl_phy_montar_v1(b, IWL_ACAO_ADD, 1, false, (uint8_t)g1_ant_tx(), g1_ant_rx());
    if (g1_ordem("PHY_CONTEXT (añadir, canal 1)", IWL_PHY_CONTEXT, b, n, 0, 0) < 0) { *motivo = "el firmware no acepta PHY_CONTEXT"; return -1; }
    ctx_phy = true;
    iwl_p32(b, 0);
    if (g1_ordem("REPLY_THERMAL_MNG_BACKOFF", IWL_G1_TT_BACKOFF, b, 4, 0, 0) < 0) klog("[IWL] 7265: aviso: sin TX_BACKOFF (se sigue)\n");
    memset(b, 0, 4);
    if (g1_ordem("POWER_TABLE", IWL_POWER_TABLE, b, 4, 0, 0) < 0) klog("[IWL] 7265: aviso: POWER_TABLE sin respuesta (se sigue)\n");
    mcc_ok = false;
    if (fw.capa_lar || iwl_fw_capa(&fw, IWL_CAPA_LAR)) {   /* la 7000 usa LAR si el firmware lo tiene (no mira la NVM) */
        inf.passo = "MCC_UPDATE";
        bool v3 = iwl_fw_capa(&fw, IWL_G1_CAPA_LAR_V3);
        memset(b, 0, IWL_MCC_TAM);
        iwl_p16(b, ('Z' << 8) | 'Z');
        b[2] = (iwl_fw_api(&fw, IWL_API_MCC_ORIGEM) || iwl_fw_capa(&fw, IWL_CAPA_MULTI_MCC)) ? IWL_MCC_SOURCE_ATUAL : 0;
        int r = g1_ordem("MCC_UPDATE", IWL_MCC_UPDATE, b, v3 ? IWL_MCC_TAM : 4u, 0, 0);
        mcc_ok = r == 0;
        if (r < 0 && (v_sw_err || v_hw_err || v_sumiu)) { *motivo = "la tarjeta falló en MCC_UPDATE"; return -1; }
        if (r < 0) klog("[IWL] 7265: aviso: MCC_UPDATE no aplicado (%u bytes): queda el regulatorio de la NVM\n", v3 ? IWL_MCC_TAM : 4u);
        else if (nresp >= 8) klog("[IWL] 7265: LAR: país %c%c, estado %u\n", resp[5], resp[4], iwl_le32(resp));
    }
    inf.passo = "cola de datos 5";
    if (g1_fila_ativar(IWL_G1_STA_AP, 0, IWL_G1_FILA_DADOS, IWL_G1_FIFO_BE, "SCD_QUEUE_CFG (cola 5, datos)") < 0) {
        *motivo = "el firmware no acepta la cola de datos";
        return -1;
    }
    memset(b, 0, 44);
    if (g1_ordem("BEACON_FILTER (apagado)", IWL_BEACON_FILTER, b, 44, 0, 0) < 0) klog("[IWL] 7265: aviso: el filtro de balizas no se pudo apagar (se sigue)\n");
    klog("[IWL] fase B (7265): firmware normal listo para buscar (antenas TX %x RX %x, DQA %s, LAR %s, %u canales por búsqueda)\n",
         g1_ant_tx(), g1_ant_rx(), dqa ? "sí" : "no", mcc_ok ? "sí" : "no", fw.n_canais_busca);
    return 0;
}

static int g1_buscar(iwl_quadro_t cb, const char **motivo)
{
    static uint8_t cmd[IWL_G1_SCAN_CAB + 12u * 64u + IWL_G1_PREQ_V1];
    uint8_t canais[64];
    if (!fw.n_canais_busca || fw.n_canais_busca > 64) {   /* el búfer «cmd» es para 64 como mucho */
        klog("[IWL] 7265: N_SCAN_CHANNELS = %u en el firmware: fuera de 1..64\n", fw.n_canais_busca);
        *motivo = "el firmware pide una lista de canales de búsqueda que no cabe";
        return -1;
    }
    uint32_t nc = iwl_g1_canais_busca(&inf.nvm, canais, fw.n_canais_busca);
    if (!nc) { *motivo = "la NVM no da ningún canal válido"; return -1; }
    uint32_t tam = iwl_g1_busca_montar(cmd, canais, nc, fw.n_canais_busca, (inf.nvm.sku & IWL_SKU_52) != 0, inf.mac, g1_ant_rx());
    cb_busca = cb;
    v_busca_fim = false;
    n_quadros = n_descartados = n_iter = 0;
    inf.passo = "SCAN_OFFLOAD_REQUEST (LMAC)";
    int r = g1_ordem("SCAN_OFFLOAD_REQUEST", IWL_G1_SCAN_LMAC, cmd, tam, 0, 0);
    if (r < 0) { cb_busca = 0; *motivo = "el firmware no acepta la búsqueda"; return -1; }
    bool ok = esperar(&v_busca_fim, 15000);
    cb_busca = 0;
    klog("[IWL] 7265: búsqueda de %u canales: %u tramas, %u descartadas, %u pases%s\n", nc, n_quadros, n_descartados, n_iter,
         ok ? "" : v_sw_err ? " (ERROR DEL FIRMWARE)" : " (sin fin de búsqueda en 15 s)");
    if (!ok && (v_sw_err || v_hw_err || v_sumiu)) { if (v_sw_err) erro_fw_mostrar(); *motivo = "la tarjeta falló durante la búsqueda"; iwl_parar(); return -1; }
    return (int)n_quadros;
}

/* ------------------------------------------------------------ fases C y D */

static void g1_desassociar(void)
{
    uint8_t b[160];
    if (assoc_feita) { iwl_g1_quota_montar(b, false); g1_ordem("TIME_QUOTA (quitar)", IWL_G1_TIME_QUOTA, b, 48, 0, 0); }
    if (g1_te_ativo) { iwl_g1_te_montar(b, IWL_ACAO_REMOVE, 0, 0, g1_te_uid); g1_ordem("TIME_EVENT (quitar)", IWL_G1_TIME_EVENT, b, 36, 0, 0); g1_te_ativo = false; }
    if (ctx_sta) { memset(b, 0, 4); g1_ordem("REMOVE_STA", IWL_REMOVE_STA, b, 4, 0, 0); ctx_sta = false; }
    if (ctx_bind) { uint32_t n = iwl_binding_montar(b, IWL_ACAO_REMOVE, 0, false); g1_ordem("BINDING (quitar)", IWL_BINDING, b, n, 0, 0); ctx_bind = false; }
    if (ctx_mac) { iwl_mac_montar(b, IWL_ACAO_REMOVE, inf.mac, c_bssid, c_canal, false, 0, 0, false, false, 0); g1_ordem("MAC_CONTEXT (quitar)", IWL_MAC_CONTEXT, b, 148, 0, 0); ctx_mac = false; }
    assoc_feita = false;
    fila1 = false;
    g1_lq = false;
    g1_lq_ht = -1;
    g1_taxa_tx = g1_taxa_rx = 0;
}

static int g1_preparar(const uint8_t bssid[6], uint8_t canal, uint16_t intervalo, const char **motivo)
{
    g1_desassociar();
    memcpy(c_bssid, bssid, 6);
    c_canal = canal;
    memset(&c_dtim, 0, sizeof c_dtim);
    uint8_t b[160];
    bool tipo = iwl_fw_api(&fw, IWL_G1_API_STA_TYPE);
    klog("[IWL] fase C (7265): canal %u; ADD_STA de %u bytes, TIME_QUOTA v1, tasas fijas (sin LQ_CMD)\n", canal, tipo ? 48u : 44u);
    klog("[IWL] fase C, paso 1/5: PHY_CONTEXT (modificar)\n");
    uint32_t n = iwl_phy_montar_v1(b, IWL_ACAO_MODIFY, canal, false, (uint8_t)g1_ant_tx(), g1_ant_rx());
    if (g1_ordem("PHY_CONTEXT (modificar)", IWL_PHY_CONTEXT, b, n, 0, 0) < 0) { *motivo = "el firmware no acepta PHY_CONTEXT"; return -1; }
    klog("[IWL] fase C, paso 2/5: MAC_CONTEXT\n");
    iwl_g1_mac_montar(b, IWL_ACAO_ADD, inf.mac, bssid, canal, false, 0, intervalo, false, false, 0);
    if (g1_ordem("MAC_CONTEXT", IWL_MAC_CONTEXT, b, 148, 0, 0) < 0) { *motivo = "el firmware no acepta MAC_CONTEXT"; g1_desassociar(); return -1; }
    ctx_mac = true;
    klog("[IWL] fase C, paso 3/5: BINDING_CONTEXT\n");
    n = iwl_binding_montar(b, IWL_ACAO_ADD, 0, false);
    if (g1_ordem("BINDING", IWL_BINDING, b, n, 0xffffffffu, 0) < 0) { *motivo = "el firmware no acepta BINDING"; g1_desassociar(); return -1; }
    ctx_bind = true;
    klog("[IWL] fase C, paso 4/5: ADD_STA\n");
    n = iwl_g1_sta_montar(b, false, IWL_G1_STA_AP, 0, bssid, 1u << IWL_G1_FILA_DADOS, 0xffff, tipo, 0 /* STA_LINK */);
    if (g1_ordem("ADD_STA", IWL_ADD_STA, b, n, 0xff, 1) < 0) { *motivo = "el firmware no acepta ADD_STA"; g1_desassociar(); return -1; }
    ctx_sta = true;
    fila1 = true;
    klog("[IWL] fase C, paso 5/5: TIME_EVENT (proteger la asociación)\n");
    iwl_g1_te_montar(b, IWL_ACAO_ADD, 900, intervalo ? intervalo / 2u : 50u, 0);
    if (g1_ordem("TIME_EVENT", IWL_G1_TIME_EVENT, b, 36, 0, 0) == 0 && nresp >= 12 && iwl_le32(resp) == 0) { g1_te_ativo = true; g1_te_uid = iwl_le32(resp + 8); }
    else klog("[IWL] 7265: aviso: sin protección de la asociación (se sigue)\n");
    tx_falhas = tx_ok = tx_cheia = 0;
    klog("[IWL] fase C (7265): lista para autenticarse con %02x:%02x:%02x:%02x:%02x:%02x en el canal %u (cola %u)\n", bssid[0], bssid[1],
         bssid[2], bssid[3], bssid[4], bssid[5], canal, IWL_G1_FILA_DADOS);
    return 0;
}

static int g1_associado(uint16_t aid, uint16_t intervalo, bool pre_curto, bool slot_curto)
{
    uint8_t b[160];
    bool tipo = iwl_fw_api(&fw, IWL_G1_API_STA_TYPE);
    klog("[IWL] fase D (7265): ADD_STA (modificar)\n");
    uint32_t n = iwl_g1_sta_montar(b, true, IWL_G1_STA_AP, 0, 0, 1u << IWL_G1_FILA_DADOS, 0xffff, tipo, 0);
    if (g1_ordem("ADD_STA (modificar)", IWL_ADD_STA, b, n, 0xff, 1) < 0) return -1;
    if (c_dtim.periodo) klog("[IWL] 7265: DTIM de la última baliza: periodo %u, contador %u, GP2 %u\n", c_dtim.periodo, c_dtim.contador, c_dtim.gp2);
    else klog("[IWL] 7265: aviso: ninguna baliza del AP con TIM; la MAC no se marca asociada en el firmware\n");
    iwl_g1_mac_montar(b, IWL_ACAO_MODIFY, inf.mac, c_bssid, c_canal, true, aid, intervalo, pre_curto, slot_curto, &c_dtim);
    if (g1_ordem("MAC_CONTEXT (asociada)", IWL_MAC_CONTEXT, b, 148, 0, 0) < 0) return -1;
    iwl_sf_montar(b);
    if (g1_ordem("SF_CFG (FULL_ON)", IWL_SF_CFG, b, 92, 0, 0) < 0) klog("[IWL] 7265: aviso: SF_CFG no aceptada\n");
    iwl_mcast_montar(b, c_bssid);
    if (g1_ordem("MCAST_FILTER", IWL_MCAST_FILTER, b, 12, 0, 0) < 0) klog("[IWL] 7265: aviso: MCAST_FILTER no aceptada\n");
    iwl_pm_montar(b, intervalo, c_dtim.periodo);
    if (g1_ordem("MAC_PM_POWER_TABLE", IWL_MAC_PM_POWER, b, 40, 0, 0) < 0) klog("[IWL] 7265: aviso: MAC_PM_POWER_TABLE no aceptada\n");
    iwl_g1_quota_montar(b, true);
    if (g1_ordem("TIME_QUOTA", IWL_G1_TIME_QUOTA, b, 48, 0, 0) < 0) klog("[IWL] 7265: aviso: TIME_QUOTA no aceptada: puede no haber tiempo de aire para datos\n");
    if (g1_te_ativo) {
        iwl_g1_te_montar(b, IWL_ACAO_REMOVE, 0, 0, g1_te_uid);
        g1_ordem("TIME_EVENT (quitar)", IWL_G1_TIME_EVENT, b, 36, 0, 0);
        g1_te_ativo = false;
    }
    assoc_feita = true;
    klog("[IWL] fase D (7265): asociada (AID %u); envíos %u bien, %u mal\n", aid & 0x3fff, tx_ok, tx_falhas);
    return 0;
}

/* Una trama por la cola 5 (iwm_tx): TB0 y TB1 con la orden (iwm_tx_cmd y la cabecera 802.11), TB2 el cuerpo; la tabla
 * de bytes del planificador. */
static int g1_enviar(const uint8_t *q, uint32_t n, bool gestao, bool eapol)
{
    if (!fila1 || n < 24 || n > 2300 || n < iwl_cab80211(q)) return -1;   /* más corta que su cabecera: ncorpo daría la vuelta */
    atender();
    if ((tx1_cur + 1) % G1_N == tx1_tail) { tx_cheia++; return -1; }
    uint32_t idx = tx1_cur;
    uint8_t *buf = (uint8_t *)(txb[idx / 2] + (idx & 1) * 2048);
    uint32_t h;
    uint32_t ncmd = iwl_g1_tx_montar_lq(buf, (uint8_t)idx, IWL_G1_FILA_DADOS, q, n, gestao, eapol, c_canal, &h,
                                        (uint32_t)(uintptr_t)buf + 4 + 8, g1_lq && assoc_feita);
    uint32_t ncorpo = n - h;
    if (ncmd + ncorpo > 2048) return -1;
    memcpy(buf + ncmd, q + h, ncorpo);
    iwl_g1_tfd_tx((uint8_t *)d_tfd1.fis + idx * IWL_G1_TFD_TAM, (uint32_t)(uintptr_t)buf, ncmd, (uint32_t)(uintptr_t)(buf + ncmd), ncorpo);
    iwl_g1_bc_por((uint8_t *)d_sched.fis + IWL_G1_FILA_DADOS * IWL_G1_BC_TAM, idx, IWL_G1_STA_AP, n, (fw.tlv_flags & IWL_G1_FLAG_DW_BC) != 0);
    barreira();
    tx1_cur = (tx1_cur + 1) % G1_N;
    wr(IWL_HBUS_TARG_WRPTR, (IWL_G1_FILA_DADOS << 8) | tx1_cur);
    if (reg_detalhe && tx_ok + tx_falhas + tx_cheia < 16)
        klog("[IWL] 7265: TX %02x%02x %u bytes por la cola %u, hueco %u (tasa fija)\n", q[0], q[1], n, IWL_G1_FILA_DADOS, idx);
    return 0;
}

/* D612: la tabla de tasas de la estación del AP (LQ_CMD); solo si cambia HT/b-g. Si el firmware no la acepta, la tasa
 * fija de antes (12 Mb/s OFDM). */
static int g1_taxa(bool ht)
{
    if (!g1_lq_permitida) {
        if (!g1_taxa_dita) klog("[IWL] 7265: tasa fija (datos a 12 Mb/s OFDM): LQ_CMD apagada (iwlwifi_lq 0)\n");
        g1_taxa_dita = true;
        g1_taxa_tx = iwl_g1_taxa(false, 5);
        return 0;
    }
    if (!ctx_sta || g1_lq_ht == (int8_t)ht) return 0;
    uint8_t b[IWL_G1_LQ_TAM];
    uint32_t n = iwl_g1_lq_montar(b, IWL_G1_STA_AP, ht);
    if (g1_ordem("LQ_CMD", IWL_G1_LQ_CMD, b, n, 0, 0) < 0) {
        g1_lq = false;
        g1_taxa_tx = iwl_g1_taxa(false, 5);
        klog("[IWL] 7265: sin LQ_CMD: datos a 12 Mb/s OFDM fijos\n");
        return -1;
    }
    g1_lq = true;
    g1_lq_ht = (int8_t)ht;
    for (uint32_t i = 0; i < 16; i++) g1_lq_tab[i] = iwl_le32(b + 20 + 4 * i);
    g1_taxa_tx = g1_lq_tab[0];   /* hasta el primer envío: por donde empieza */
    klog("[IWL] 7265: LQ_CMD: datos con la tabla de la estación (%s; el firmware baja un escalón cada dos intentos)\n",
         ht ? "HT20 MCS 7 a 0, antena A" : "OFDM 54 a 12 Mb/s");
    return 0;
}
