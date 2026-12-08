// SPDX-License-Identifier: GPL-2.0-or-later
/* wifi_iwl7265_anfitriao.c - pruebas en el anfitrion de la logica pura de la Intel 7265 (familia 7000, D612):
 * variante, analisis del firmware (INIT, DEF_CALIB, N_SCAN_CHANNELS, FLAGS), y las estructuras que se mandan al
 * firmware con sus desplazamientos (los de if_iwmreg.h de OpenBSD, comprobados con sizeof/offsetof). Compila los
 * MISMOS archivos que el kernel. Imprime «ok ...», «FALHA ...» y, al final, «TUDO OK» si todo pasa. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../kernel/rede/wifi_pcie_logica.h"
#include "../../kernel/rede/wifi_iwlwifi_logica.h"

static int falhas, oks;
static void check(bool c, const char *o_que)
{
    if (c) { oks++; printf("ok %s\n", o_que); }
    else { falhas++; printf("FALHA %s\n", o_que); }
}

static uint8_t fwbin[8192];
static uint32_t nfw;

static void fw_cab(void)
{
    memset(fwbin, 0, sizeof fwbin);
    iwl_p32(fwbin + 4, IWL_TLV_MAGIC);
    memcpy(fwbin + 8, "N/A::sagui7265", 14);
    nfw = IWL_TLV_CAB;
}

static void fw_tlv(uint32_t tipo, const void *d, uint32_t n)
{
    iwl_p32(fwbin + nfw, tipo);
    iwl_p32(fwbin + nfw + 4, n);
    memcpy(fwbin + nfw + 8, d, n);
    nfw += 8 + ((n + 3) & ~3u);
}

static void fw_sec(uint32_t tipo, uint32_t devoff, uint32_t n, uint8_t v)
{
    uint8_t b[64];
    iwl_p32(b, devoff);
    memset(b + 4, v, n);
    fw_tlv(tipo, b, 4 + n);
}

static void variante(void)
{
    iwl_variante_t v;
    const char *m = "";
    check(iwl_escolher_variante(0x095a, 0x00000210, 0, &v, &m) == 0 && v.familia == IWL_FAM_7000 && !strcmp(v.fw, IWL_FW_7265D) && v.max_tfd == 256,
          "095a con CSR_HW_REV tipo 0x021: 7265D, firmware 7265D-29, familia 7000");
    check(iwl_escolher_variante(0x095a, 0x00000213, 0, &v, &m) == 0 && !strcmp(v.fw, IWL_FW_7265D), "095a 7265D con paso/guion distinto: sigue 7265D");
    check(iwl_escolher_variante(0x095b, 0x00000144, 0, &v, &m) == 0 && v.familia == IWL_FAM_7000 && !strcmp(v.fw, IWL_FW_7265),
          "095b con otro tipo de MAC: 7265 sin D, firmware 7265-17");
    check(iwl_escolher_variante(0x095a, 0xffffffffu, 0, &v, &m) < 0, "095a sin respuesta (CSR_HW_REV 0xffffffff): no se toca");
    check(iwl_escolher_variante(0x08b1, 0x00000144, 0, &v, &m) < 0, "7260 (08b1): no soportada");
    const wpci_chip_t *c = wpci_buscar(0x8086, 0x095a), *c2 = wpci_buscar(0x8086, 0x095b);
    check(c && c->fam == WPCI_FAM_INTEL_IWL && c2 && c2->fam == WPCI_FAM_INTEL_IWL, "catalogo: 8086:095a y 8086:095b son Intel iwlwifi");
}

static void analisador(void)
{
    const char *e = "";
    static iwl_fw_t f;
    fw_cab();
    { uint8_t b[12]; iwl_p32(b, 17); iwl_p32(b + 4, 0xbfb58538u); iwl_p32(b + 8, 0); fw_tlv(IWL_TLV_FW_VERSION, b, 12); }
    { uint8_t b[4]; iwl_p32(b, 0x00330018u); fw_tlv(IWL_TLV_PHY_SKU, b, 4); }
    { uint8_t b[4]; iwl_p32(b, 40); fw_tlv(IWL_TLV_N_SCAN_CANAIS, b, 4); }
    { uint8_t b[4]; iwl_p32(b, 0x7f4bfb5bu); fw_tlv(IWL_TLV_FLAGS, b, 4); }
    { uint8_t b[12]; iwl_p32(b, 0); iwl_p32(b + 4, 0x008c15fbu); iwl_p32(b + 8, 0x9133); fw_tlv(IWL_TLV_DEF_CALIB, b, 12); }
    { uint8_t b[12]; iwl_p32(b, 1); iwl_p32(b + 4, 0x008c15fbu); iwl_p32(b + 8, 0); fw_tlv(IWL_TLV_DEF_CALIB, b, 12); }
    fw_sec(IWL_TLV_SEC_RT, 0x800000, 16, 1); fw_sec(IWL_TLV_SEC_RT, 0x0, 8, 2); fw_sec(IWL_TLV_SEC_RT, IWL_SEP_CPU1_CPU2, 0, 0);
    fw_sec(IWL_TLV_SEC_INIT, 0x800000, 8, 3); fw_sec(IWL_TLV_SEC_INIT, 0x40000, 12, 4); fw_sec(IWL_TLV_SEC_INIT, IWL_SEP_CPU1_CPU2, 0, 0);
    check(iwl_fw_analisar_fam(fwbin, nfw, &f, &e, true) == 0 && f.gen1 && f.n_lmac == 2 && f.n_init == 2 && f.n_canais_busca == 40 &&
          f.tlv_flags == 0x7f4bfb5bu && f.calib_flow[0] == 0x008c15fbu && f.calib_evento[0] == 0x9133 && f.calib_evento[1] == 0 &&
          f.sec_init[1].devoff == 0x40000 && f.sec_init[1].tam == 12 && fwbin[f.sec_init[1].ini] == 4, "firmware 7000 sintetico: RT 2 + INIT 2 secciones, calibracion, 40 canales, banderas");
    static iwl_fw_t g;
    check(iwl_fw_analisar(fwbin, nfw, &g, &e) < 0, "el mismo firmware con el analizador de la 22000: rechazado (sin UMAC)");
    /* sin INIT: error */
    fw_cab();
    { uint8_t b[4]; iwl_p32(b, 40); fw_tlv(IWL_TLV_N_SCAN_CANAIS, b, 4); }
    fw_sec(IWL_TLV_SEC_RT, 0x800000, 16, 1); fw_sec(IWL_TLV_SEC_RT, IWL_SEP_CPU1_CPU2, 0, 0);
    check(iwl_fw_analisar_fam(fwbin, nfw, &f, &e, true) < 0, "firmware 7000 sin imagen INIT: rechazado");

    /* el de verdad, si esta (input_share, fuera de git) */
    const char *rutas[] = { "input_share/firmware/iwlwifi/" IWL_FW_7265D, "input_share/firmware/iwlwifi/" IWL_FW_7265 };
    for (int k = 0; k < 2; k++) {
        FILE *fp = fopen(rutas[k], "rb");
        if (!fp) { printf("VAL sin %s (se salta)\n", rutas[k]); continue; }
        static uint8_t big[2 << 20];
        size_t n = fread(big, 1, sizeof big, fp);
        fclose(fp);
        static iwl_fw_t r;
        int rr = iwl_fw_analisar_fam(big, (uint32_t)n, &r, &e, true);
        printf("VAL %s: %d (%s) version %u.%08x, RT %u, INIT %u, canales %u, banderas %08x, PHY_SKU %08x, calib0 %08x/%08x calib1 %08x/%08x, CMD_VERSIONS %u\n",
               rutas[k], rr, rr ? e : "bien", r.versao[0], r.versao[1], r.n_lmac, r.n_init, r.n_canais_busca, r.tlv_flags, r.phy_sku,
               r.calib_flow[0], r.calib_evento[0], r.calib_flow[1], r.calib_evento[1], r.n_cmdv);
        for (uint32_t i = 0; i < r.n_init; i++) printf("VAL   INIT %u: %08x %u bytes\n", i, r.sec_init[i].devoff, r.sec_init[i].tam);
        for (uint32_t i = 0; i < r.n_lmac; i++) printf("VAL   RT %u: %08x %u bytes\n", i, r.sec[i].devoff, r.sec[i].tam);
        bool secoes_ok = true;
        for (uint32_t i = 0; i < r.n_init; i++) if (r.sec_init[i].ini + r.sec_init[i].tam > n) secoes_ok = false;
        for (uint32_t i = 0; i < r.n_lmac; i++) if (r.sec[i].ini + r.sec[i].tam > n) secoes_ok = false;
        if (k == 0) {
            check(rr == 0 && r.versao[0] == 29 && r.n_lmac == 3 && r.n_init == 3 && r.n_canais_busca == 40 && (r.tlv_flags & IWL_G1_FLAG_DW_BC) &&
                  r.phy_sku == 0x00330018u && r.calib_flow[1] == 0x008c15fbu && iwl_fw_capa(&r, IWL_CAPA_DQA) && iwl_fw_capa(&r, IWL_G1_CAPA_LAR_V3) &&
                  !iwl_fw_api(&r, IWL_G1_API_STA_TYPE) && secoes_ok, "7265D-29 de verdad: 3+3 secciones, 40 canales, DW_BC, DQA, LAR v3, sin STA_TYPE");
            check(iwl_g1_cmd_ver(&r, 0x18) == 7 && iwl_g1_cmd_ver(&r, 0x08) == 1 && iwl_g1_cmd_ver(&r, 0x2b) == 1 && iwl_g1_cmd_ver(&r, 0x28) == 3 &&
                  iwl_g1_cmd_ver(&r, 0x29) == 2 && iwl_g1_cmd_ver(&r, 0x51) == 1 && iwl_g1_cmd_ver(&r, 0x88) == 2 && iwl_g1_cmd_ver(&r, 0x1c) == 5,
                  "7265D-29: CMD_VERSIONS en el grupo 0 (ADD_STA v7, PHY v1, BINDING v1, MAC v3, TIME_EVENT v2, SCAN v1, NVM v2, TX v5)");
        } else {
            check(rr == 0 && r.versao[0] == 17 && r.n_lmac == 2 && r.n_init == 2 && r.n_canais_busca > 0 && r.phy_sku == 0x00330018u &&
                  !iwl_fw_capa(&r, IWL_G1_CAPA_LAR_V3) && secoes_ok, "7265-17 de verdad: 2+2 secciones, sin LAR v3 (MCC de 4 bytes)");
        }
    }
}

static void estruturas(void)
{
    uint8_t b[2048];
    /* cabecera corta (grupo 0) y ancha */
    uint8_t d[4] = { 1, 2, 3, 4 };
    check(iwl_g1_cmd_montar(b, IWL_ID(0, 0x88), 7, 0, d, 4) == 8 && b[0] == 0x88 && b[1] == 0 && b[2] == 7 && b[3] == 0 && b[4] == 1,
          "cabecera corta del grupo 0 (4 bytes)");
    check(iwl_g1_cmd_montar(b, IWL_DQA_ENABLE, 3, 0, d, 4) == 12 && b[0] == 0 && b[1] == 5 && b[2] == 3 && iwl_le16(b + 4) == 4 && b[8] == 1,
          "cabecera ancha (DQA_ENABLE, grupo 5: 8 bytes)");
    /* TFD */
    iwl_g1_tfd_cmd(b, 0x12345600u, 100);
    check(b[3] == 1 && iwl_le32(b + 4) == 0x12345600u && iwl_le16(b + 8) == (100u << 4), "TFD de una orden: un TB con la longitud << 4");
    check(iwl_g1_tfd_tx(b, 0x1000, 92, 0x1100, 50) == 3 && b[3] == 3 && iwl_le16(b + 8) == (16u << 4) && iwl_le32(b + 10) == 0x1010 &&
          iwl_le16(b + 14) == (76u << 4) && iwl_le32(b + 16) == 0x1100 && iwl_le16(b + 20) == (50u << 4), "TFD de una trama: TB0 16, TB1 el resto, TB2 el cuerpo");
    /* tabla de bytes */
    memset(b, 0, IWL_G1_BC_TAM);
    iwl_g1_bc_por(b, 3, 0, 100, true);
    check(iwl_le16(b + 6) == 27 && iwl_le16(b + 2 * (256 + 3)) == 27, "tabla de bytes: (100+8)/4 = 27 y el duplicado tras las 256");
    iwl_g1_bc_por(b, 100, 1, 100, false);
    check(iwl_le16(b + 200) == ((1u << 12) | 108) && iwl_le16(b + 2 * (256 + 100)) == 0, "tabla de bytes en bytes, estacion 1; sin duplicado pasado el 64");
    /* ALIVE v3 */
    memset(b, 0, 68);
    iwl_p16(b, IWL_ALIVE_OK); iwl_p32(b + 4, 0x9ef079ed); iwl_p32(b + 8, 29); iwl_p32(b + 20, 0x800a3000); iwl_p32(b + 40, 0x800000);
    iwl_alive_t a; uint32_t scd = 0;
    check(iwl_g1_alive_ler(b, 68, &a, &scd) && a.estado == IWL_ALIVE_OK && a.lmac_err == 0x800a3000 && scd == 0x800000 && a.lmac_maior == 29,
          "ALIVE v3 (68 bytes): estado, tabla de error en 20, planificador en 40");
    check(!iwl_g1_alive_ler(b, 116, &a, &scd), "ALIVE de otro tamano: no se acepta");
    memset(b, 0, 64);
    iwl_p16(b, IWL_ALIVE_OK); b[4] = 3; b[5] = 17; iwl_p32(b + 20, 0x800a4000); iwl_p32(b + 40, 0x800400); iwl_p32(b + 56, 0x123);
    check(iwl_g1_alive_ler(b, 64, &a, &scd) && a.versao == 2 && a.lmac_maior == 17 && a.lmac_menor == 3 && a.lmac_err == 0x800a4000 &&
          scd == 0x800400 && a.umac_err == 0x123, "ALIVE v2 (64 bytes): versiones de 8 bits, error en 20, planificador en 40 (como iwm)");
    check(iwl_g1_alive_ler(b, 44, &a, &scd) && a.versao == 1 && scd == 0x800400 && a.umac_err == 0, "ALIVE v1 (44 bytes)");
    /* NVM_ACCESS */
    check(iwl_g1_nvm_pedido(b, 1, 2048, 2048) == 8 && iwl_le16(b + 2) == 1 && iwl_le16(b + 4) == 2048 && iwl_le16(b + 6) == 2048, "NVM_ACCESS: seccion, desplazamiento, longitud");
    {
        uint8_t r[16] = { 0 }; const uint8_t *dd; uint16_t l;
        iwl_p16(r, 2048); iwl_p16(r + 2, 4);
        check(iwl_g1_nvm_resposta(r, 12, 2048, 2048, &dd, &l) == 0 && l == 4 && dd == r + 8, "respuesta de NVM_ACCESS buena");
        iwl_p16(r + 6, 1);
        check(iwl_g1_nvm_resposta(r, 12, 2048, 2048, &dd, &l) < 0, "respuesta de NVM_ACCESS con estado de error: rechazada");
        iwl_p16(r + 6, 0);
        check(iwl_g1_nvm_resposta(r, 12, 0, 2048, &dd, &l) < 0, "respuesta de NVM_ACCESS de otro desplazamiento: rechazada");
    }
    /* NVM de la 7000 (sintetica) */
    {
        static uint8_t hw[256], sw[256];
        memset(hw, 0, sizeof hw); memset(sw, 0, sizeof sw);
        iwl_p16(sw, 0x0c11); iwl_p16(sw + 2, (3u << 8) | (3u << 12)); iwl_p16(sw + 4, IWL_SKU_24 | IWL_SKU_52 | IWL_SKU_11N | IWL_SKU_11AC);
        iwl_p16(sw + 6, 1);
        for (int i = 0; i < 13; i++) iwl_p16(sw + 2 * (0x20 + i), IWL_CANAL_VALIDO);
        iwl_p16(sw + 2 * (0x20 + 14), IWL_CANAL_VALIDO);   /* 36 */
        const uint8_t mac[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
        uint8_t *m = hw + 2 * 0x15;
        m[0] = mac[1]; m[1] = mac[0]; m[2] = mac[3]; m[3] = mac[2]; m[4] = mac[5]; m[5] = mac[4];
        iwl_nvm_t nv; uint8_t mo[6];
        check(iwl_g1_nvm_analisar(hw, sizeof hw, sw, sizeof sw, &nv, mo) && !memcmp(mo, mac, 6) && nv.tx == 3 && nv.rx == 3 && nv.canais == 14 &&
              (nv.sku & IWL_SKU_52) && nv.versao == 0x0c11, "NVM 7000: MAC de la palabra 0x15 (pares cambiados), antenas, 14 canales validos");
        uint8_t cs[64];
        uint32_t nc = iwl_g1_canais_busca(&nv, cs, 40);
        check(nc == 14 && cs[0] == 1 && cs[12] == 13 && cs[13] == 36, "canales de la busqueda: 1-13 y 36");
        check(!iwl_g1_nvm_analisar(hw, 20, sw, sizeof sw, &nv, mo), "NVM HW corta: rechazada");
    }
    /* base de datos PHY */
    {
        static iwl_phydb_t p;
        iwl_phydb_limpar(&p);
        uint8_t n1[12] = { 0 }, n2[10] = { 0 }, n3[10] = { 0 }, n4[8] = { 0 };
        iwl_p16(n1, 5); iwl_p16(n1 + 2, 8); iwl_p16(n1 + 4, 2);     /* TXP grupo 2 */
        iwl_p16(n2, 1); iwl_p16(n2 + 2, 6);                         /* CFG */
        iwl_p16(n3, 4); iwl_p16(n3 + 2, 6); iwl_p16(n3 + 4, 0);     /* PAPD grupo 0 */
        iwl_p16(n4, 2); iwl_p16(n4 + 2, 4);                         /* NCH */
        check(iwl_phydb_guardar(&p, n1, 12) && iwl_phydb_guardar(&p, n2, 10) && iwl_phydb_guardar(&p, n3, 10) && iwl_phydb_guardar(&p, n4, 8) &&
              iwl_phydb_guardar(&p, n2, 10) && p.n == 4, "base PHY: 4 entradas (la CFG repetida sustituye)");
        int o0 = iwl_phydb_ordem(&p, 0), o1 = iwl_phydb_ordem(&p, 1), o2 = iwl_phydb_ordem(&p, 2), o3 = iwl_phydb_ordem(&p, 3);
        check(o0 >= 0 && p.e[o0].tipo == 1 && p.e[o1].tipo == 2 && p.e[o2].tipo == 4 && p.e[o3].tipo == 5 && p.e[o3].grupo == 2 &&
              iwl_phydb_ordem(&p, 4) < 0, "base PHY: orden de envio CFG, NCH, PAPD, TXP");
        uint8_t mal[6] = { 3, 0, 2, 0, 0, 0 };
        check(!iwl_phydb_guardar(&p, mal, 6) && p.invalidas == 1, "base PHY: el tipo 3 (sin uso) se rechaza");
        uint8_t largo[8] = { 1, 0, 0xff, 0x7f, 0, 0, 0, 0 };
        check(!iwl_phydb_guardar(&p, largo, 8), "base PHY: longitud mayor que la notificacion: rechazada");
    }
    /* PHY_CFG con los disparadores de la imagen */
    {
        static iwl_fw_t f; memset(&f, 0, sizeof f);
        f.phy_sku = 0x00330018u; f.calib_flow[1] = 0x11; f.calib_evento[1] = 0x22; f.calib_flow[0] = 0x33; f.calib_evento[0] = 0x44;
        check(iwl_g1_phy_cfg_montar(b, &f, 1) == 12 && iwl_le32(b) == 0x00330018u && iwl_le32(b + 4) == 0x11 && iwl_le32(b + 8) == 0x22,
              "PHY_CONFIGURATION de la INIT: phy_sku, flow, event");
        check(iwl_g1_phy_cfg_montar(b, &f, 0) == 12 && iwl_le32(b + 4) == 0x33 && iwl_le32(b + 8) == 0x44, "PHY_CONFIGURATION de la normal");
    }
    /* SF INIT_OFF */
    check(iwl_g1_sf_init_off(b) == 92 && iwl_le32(b) == 3 && iwl_le32(b + 8) == 8192 && iwl_le32(b + 52) == 400 && iwl_le32(b + 56) == 160,
          "SF_CFG INIT_OFF: estado 3, marcas, tiempos por omision");
    /* ADD_STA v7 */
    {
        const uint8_t ap[6] = { 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff };
        check(iwl_g1_sta_montar(b, false, 0, 0, ap, 1u << 5, 0xffff, false, 0) == 44 && b[0] == 0 && iwl_le16(b + 2) == 0xffff &&
              !memcmp(b + 8, ap, 6) && b[16] == 0 && iwl_le32(b + 40) == (1u << 5), "ADD_STA v7: 44 bytes, direccion en 8, sta_id en 16, colas en 40");
        check(iwl_g1_sta_montar(b, true, 0, 0, 0, 1u << 5, 0xffff, true, 0) == 48 && b[0] == 1 && b[17] == 0x82 && b[8] == 0,
              "ADD_STA (modificar) con STA_TYPE: 48 bytes, sin direccion, modify_mask QUEUES (bit 7) y TID_DISABLE_TX (bit 1), no los de BA (3 y 4)");
        check(iwl_g1_sta_montar(b, false, 1, 4, 0, 1u << 1, 0xffff, true, 4) == 48 && b[35] == 4 && b[16] == 1 && iwl_le32(b + 4) == 4,
              "ADD_STA auxiliar: sta 1, MAC 4, station_type en 35");
    }
    /* SCD_QUEUE_CFG, TIME_EVENT, TIME_QUOTA */
    check(iwl_g1_fila_montar(b, 0, 0, 5, true, 1) == 12 && b[1] == 0 && b[3] == 5 && b[4] == 1 && b[6] == 1 && b[7] == 64, "SCD_QUEUE_CFG: cola 5, FIFO BE, ventana 64");
    check(iwl_g1_te_montar(b, IWL_ACAO_ADD, 900, 50, 0) == 36 && iwl_le32(b + 4) == IWL_ACAO_ADD && iwl_le32(b + 16) == 50 && iwl_le32(b + 28) == 900 &&
          b[32] == 1 && iwl_le16(b + 34) == 0x803, "TIME_EVENT: accion, retraso, duracion, repeticion, politica");
    check(iwl_g1_te_montar(b, IWL_ACAO_REMOVE, 0, 0, 0x1234) == 36 && iwl_le32(b + 8) == 0x1234, "TIME_EVENT (quitar): con el uid");
    check(iwl_g1_quota_montar(b, true) == 48 && iwl_le32(b) == 0 && iwl_le32(b + 4) == 128 && iwl_le32(b + 12) == 0xffffffffu &&
          iwl_le32(b + 36) == 0xffffffffu, "TIME_QUOTA: binding 0 con 128, los demas invalidos");
    check(iwl_g1_quota_montar(b, false) == 48 && iwl_le32(b) == 0xffffffffu, "TIME_QUOTA (quitar): todos invalidos");
    /* busqueda LMAC */
    {
        uint8_t cs[3] = { 1, 6, 36 };
        const uint8_t mac[6] = { 2, 0, 0, 0, 0, 1 };
        uint32_t t = iwl_g1_busca_montar(b, cs, 3, 40, true, mac, 3);
        check(t == 764 + 12 * 40 + 528 && b[4] == 3 && b[6] == 110 && iwl_le16(b + 10) == ((3u << 1) | (3u << 7) | (3u << 4) | 1u) &&
              (iwl_le32(b + 12) & 0x8b) == 0x8b && iwl_le32(b + 24) == 1 && iwl_le32(b + 36) == iwl_g1_taxa(true, 10) && b[40] == IWL_G1_STA_AUX &&
              iwl_le32(b + 48) == iwl_g1_taxa(false, 13) && iwl_le32(b + 736) == 2 && b[750] == 1 && iwl_le16(b + 758) == 1,
              "busqueda LMAC: 1772 bytes, 3 canales, pasiva, CCK 1 Mb/s en 2,4 y 6 Mb/s en 5, una iteracion, sin EBS");
        check(iwl_le32(b + 764) == (1u << 28) && iwl_le16(b + 768) == 1 && iwl_le16(b + 764 + 24 + 4) == 36 && iwl_le16(b + 764 + 480 + 2) == 26 &&
              b[764 + 480 + 16] == 0x40, "busqueda LMAC: canales (12 bytes) y la solicitud de sondeo v1 al final");
    }
    /* TX_CMD */
    {
        uint8_t q[64] = { 0xb0, 0, 0, 0, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff };   /* autenticacion (gestion) */
        uint32_t h;
        uint32_t nc = iwl_g1_tx_montar(b, 9, 5, q, 30, true, false, 6, &h, 0x1000c);
        check(nc == 60 + 24 && h == 24 && b[0] == IWL_TX_CMD && b[2] == 9 && b[3] == 5 && iwl_le16(b + 4) == 30 && (iwl_le32(b + 8) & 0x8) &&
              iwl_le32(b + 16) == iwl_g1_taxa(true, 10) && b[20] == 0 && iwl_le32(b + 44) == 0xffffffffu && iwl_le32(b + 48) == 0x1000c &&
              b[55] == 8 && !memcmp(b + 60, q, 24), "TX_CMD de gestion: 60 + cabecera, CCK 1 Mb/s en 2,4 GHz, ACK, TID 8, scratch");
        uint8_t dq[64] = { 0x08, 0x01, 0, 0, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff };
        nc = iwl_g1_tx_montar(b, 1, 5, dq, 60, false, false, 36, &h, 0);
        check(nc == 84 && iwl_le32(b + 16) == iwl_g1_taxa(false, 5) && b[55] == 0, "TX_CMD de datos: 12 Mb/s OFDM, TID 0");
        nc = iwl_g1_tx_montar(b, 1, 5, dq, 60, false, true, 6, &h, 0);
        check(iwl_le32(b + 16) == iwl_g1_taxa(true, 10), "TX_CMD de EAPOL: a la tasa minima");
        uint8_t qq[64] = { 0x88, 0x01 };   /* QoS: cabecera de 26, relleno 2 */
        nc = iwl_g1_tx_montar(b, 1, 5, qq, 60, false, false, 6, &h, 0);
        check(h == 26 && nc == 60 + 28 && (iwl_le32(b + 8) & (1u << 20)) && (iwl_le16(b + 6) & (1u << 13)), "TX_CMD con cabecera de 26: relleno (MH_PAD y OFFLD_PAD)");
    }
    /* D612 (745 G3, 2026-12-07): LQ_CMD y los datos por la tabla de la estación */
    {
        uint8_t lq[IWL_G1_LQ_TAM];
        uint32_t nl = iwl_g1_lq_montar(lq, IWL_G1_STA_AP, true);
        check(nl == 88 && lq[0] == IWL_G1_STA_AP && lq[6] == 1 && iwl_le32(lq + 20) == ((1u << 14) | (1u << 8) | 7u) &&
              iwl_le32(lq + 20 + 4 * 15) == ((1u << 14) | (1u << 8)) && iwl_le32(lq + 84) == 0,
              "LQ_CMD HT: 88 bytes, antena A, de MCS 7 a MCS 0 (rs_table[16]), ss_params 0");
        iwl_g1_lq_montar(lq, IWL_G1_STA_AP, false);
        check(iwl_le32(lq + 20) == iwl_g1_taxa(false, 3) && iwl_le32(lq + 20 + 4 * 15) == iwl_g1_taxa(false, 5), "LQ_CMD sin HT: OFDM de 54 a 12 Mb/s");
        uint8_t dq[64] = { 0x08, 0x01, 0, 0, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff };
        uint32_t h;
        iwl_g1_tx_montar_lq(b, 1, 5, dq, 60, false, false, 6, &h, 0, true);
        check((iwl_le32(b + 8) & IWL_G1_TX_STA_RATE) && iwl_le32(b + 16) == 0 && b[22] == 0 && b[54] == 15,
              "TX_CMD de datos con la tabla: STA_RATE, sin tasa fija, desde el índice 0, 15 reintentos");
        iwl_g1_tx_montar_lq(b, 1, 5, dq, 60, false, true, 6, &h, 0, true);
        check(!(iwl_le32(b + 8) & IWL_G1_TX_STA_RATE) && iwl_le32(b + 16) == iwl_g1_taxa(true, 10), "EAPOL sigue a la tasa mínima aunque haya tabla");
        uint8_t mq[64] = { 0x08, 0x01, 0, 0, 0x01, 0, 0x5e, 0, 0, 1 };
        iwl_g1_tx_montar_lq(b, 1, 5, mq, 60, false, false, 6, &h, 0, true);
        check(!(iwl_le32(b + 8) & IWL_G1_TX_STA_RATE), "multidifusión sin la tabla");
    }
    /* D612 (2026-12-08): la tasa real para «wifi estado» (antes «1 Mb/s» y «MCS 4294967284») */
    {
        uint8_t lq[IWL_G1_LQ_TAM];
        uint32_t tab[16];
        iwl_g1_lq_montar(lq, IWL_G1_STA_AP, true);
        for (int i = 0; i < 16; i++) tab[i] = iwl_le32(lq + 20 + 4 * i);
        check(iwl_g1_taxa_indice(tab[0]) == 19 && iwl_g1_taxa_indice(tab[15]) == 12, "índice de tasa: MCS 7 = 19, MCS 0 = 12 (WN_TAXA_MCS0)");
        check(iwl_g1_taxa_indice(iwl_g1_taxa(true, 10)) == 0 && iwl_g1_taxa_indice(iwl_g1_taxa(true, 110)) == 3 &&
              iwl_g1_taxa_indice(iwl_g1_taxa(false, 13)) == 4 && iwl_g1_taxa_indice(iwl_g1_taxa(false, 5)) == 6 &&
              iwl_g1_taxa_indice(iwl_g1_taxa(false, 3)) == 11, "índice de tasa: CCK 1 y 11, OFDM 6, 12 y 54 Mb/s");
        check(iwl_g1_taxa_indice(0) == 0xFF && iwl_g1_taxa_indice((1u << 14) | (1u << 8) | 9u) == 0xFF &&
              iwl_g1_taxa_indice((1u << 14) | (1u << 8) | (1u << 11) | 7u) == 0xFF, "índice de tasa: nada, MIMO y 40 MHz no se saben");
        check(iwl_g1_taxa_final(tab[0], 0, tab, true) == tab[0] && iwl_g1_taxa_final(tab[0], 3, tab, true) == tab[3] &&
              iwl_g1_taxa_indice(iwl_g1_taxa_final(tab[0], 3, tab, true)) == 18 && iwl_g1_taxa_final(tab[0], 40, tab, true) == tab[15],
              "tasa final: la entrada de la tabla tras los intentos fallidos (3 fallos: MCS 6), tope en la última");
        check(iwl_g1_taxa_final(iwl_g1_taxa(false, 5), 2, tab, false) == iwl_g1_taxa(false, 5), "sin tabla: la inicial");
        uint8_t ph[68] = { 0 };
        ph[22] = 2; ph[28] = 33; ph[56] = 0x07; ph[57] = 0x41;
        iwl_g1_phy_t f;
        check(iwl_g1_phy_ler(ph, 68, &f) && f.taxa == 0x4107u && iwl_g1_taxa_indice(f.taxa) == 19, "RX: rate_n_flags en el byte 56 (MCS 7)");
    }
    /* RX */
    {
        uint8_t ph[68] = { 0 };
        ph[1] = 2; iwl_p32(ph + 4, 123456); iwl_p16(ph + 22, 11); iwl_p32(ph + 28, (45u) | (52u << 8));
        iwl_g1_phy_t p;
        check(iwl_g1_phy_ler(ph, 68, &p) && p.canal == 11 && p.dbm == -45 && p.gp2 == 123456, "REPLY_RX_PHY: canal, energia de la mejor antena, GP2");
        ph[1] = 30;
        check(!iwl_g1_phy_ler(ph, 68, &p), "REPLY_RX_PHY con cfg_phy_cnt imposible: descartado");
        uint8_t mp[80] = { 0 };
        iwl_p16(mp, 40); iwl_p32(mp + 4 + 40, IWL_MPDU_CRC_OK | IWL_MPDU_OVR_OK);
        check(iwl_g1_mpdu_ler(mp, 48) == 40, "REPLY_RX_MPDU bueno: longitud de la trama");
        iwl_p32(mp + 4 + 40, IWL_MPDU_OVR_OK);
        check(iwl_g1_mpdu_ler(mp, 48) == 0, "REPLY_RX_MPDU sin CRC_OK: descartado");
        check(iwl_g1_mpdu_ler(mp, 30) == 0, "REPLY_RX_MPDU corto: descartado");
        uint8_t tr[40] = { 0 }; iwl_p16(tr + 36, 0x0001);
        check(iwl_g1_tx_estado(tr, 40) == 1 && iwl_g1_tx_estado(tr, 20) == 0xffff, "respuesta de TX: estado en 36");
    }
    /* MAC_CONTEXT: EDCA de la 7000 y reciprocos */
    {
        const uint8_t mac[6] = { 2, 0, 0, 0, 0, 1 }, ap[6] = { 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff };
        iwl_dtim_t dt = { 1000, 5000, 1, 3 };
        check(iwl_g1_mac_montar(b, IWL_ACAO_MODIFY, mac, ap, 6, true, 1, 100, false, true, &dt) == 148 && b[60 + 5] == 1 && b[60 + 8 + 5] == 2 &&
              b[60 + 8 + 4] == 3 && b[60 + 32] == 0 && iwl_le32(b + 100) == 1 && iwl_le32(b + 120) == 0xffffffffu / 100 &&
              iwl_le32(b + 128) == 0xffffffffu / 300, "MAC_CONTEXT 7000: BK en el FIFO 0, BE en el 1, nada en ac[4]; reciprocos del intervalo y del DTIM");
    }
    /* direcciones de registros */
    check(IWL_G1_FH_CBBC(0) == 0x19d0 && IWL_G1_FH_CBBC(5) == 0x19e4 && IWL_G1_FH_CBBC(16) == 0x1bf0 && IWL_G1_FH_CBBC(20) == 0x1b20 &&
          IWL_G1_FH_TCSR_CONFIG(9) == 0x1e20 && IWL_G1_FH_TCSR_BUF_STS(9) == 0x1e28 && IWL_G1_FH_TFDIB_CTRL0(9) == 0x1948 &&
          IWL_G1_SCD_STATUS(0) == 0xa02d0c && IWL_G1_SCD_RDPTR(5) == 0xa02c7c, "registros del FH y del SCD (iwl-fh.h, iwl-prph.h)");
    check(iwl_prph_endereco(IWL_G1_SCD_SRAM_BASE, false) == 0x03002c00u && iwl_prph_endereco(IWL_G1_APMG_CLK_EN, false) == 0x03003004u,
          "PRPH de la 7000: mascara 0xfffff y los bits 24-25");
    check(IWL_G1_RX_CONFIG == 0x80801114u, "configuracion de la RX legada (4 KB, 256 descriptores, aviso al host, RB_TIMEOUT 0x11)");
    check(iwl_g1_nic_config(0, 0x210 | 0x1 | 0x8, 0x00330018u) == (0x1u | (0x2u << 2) | (0u << 10) | (0x2u << 14) | (0x1u << 12)),
          "HW_IF_CONFIG de la 7000: guion y paso de la MAC, tipo/paso/guion de la radio del PHY_SKU");
}

int main(void)
{
    variante();
    analisador();
    estruturas();
    printf("%d ok, %d fallos\n", oks, falhas);
    if (!falhas) printf("TUDO OK\n");
    return falhas ? 1 : 0;
}
