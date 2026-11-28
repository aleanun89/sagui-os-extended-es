// SPDX-License-Identifier: GPL-2.0-or-later
/* wifi_iwlwifi_anfitriao.c - pruebas en el anfitrion de las partes puras de Intel iwlwifi (D516):
 * catalogo PCI (wifi_pcie_logica.h) y decodificacion de CSR_HW_REV y CSR_HW_RF_ID
 * (wifi_iwlwifi_logica.h). Compila los MISMOS archivos que el kernel. Imprime «ok ...», «FALHA ...»
 * y, al final, «TUDO OK» si todo pasa. */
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

/* ---------------------------------------------------------------- fase A (D516): firmware, comandos, NVM */

static uint8_t fwbin[4096];
static uint32_t nfw;

static void fw_cab(void)
{
    memset(fwbin, 0, sizeof fwbin);
    iwl_p32(fwbin + 4, IWL_TLV_MAGIC);
    memcpy(fwbin + 8, "release/prueba::sagui", 21);
    nfw = IWL_TLV_CAB;
}

static void fw_tlv(uint32_t tipo, const void *d, uint32_t n, bool rellenar)
{
    iwl_p32(fwbin + nfw, tipo);
    iwl_p32(fwbin + nfw + 4, n);
    memcpy(fwbin + nfw + 8, d, n);
    nfw += 8 + (rellenar ? ((n + 3) & ~3u) : n);
}

static void fw_sec(uint32_t devoff, uint32_t ndados, uint8_t marca)
{
    uint8_t b[64];
    iwl_p32(b, devoff);
    memset(b + 4, marca, ndados);
    fw_tlv(IWL_TLV_SEC_RT, b, 4 + ndados, true);
}

/* Un firmware sintetico como los de verdad: 2 LMAC, separador, 3 UMAC, separador de paginacion, 2 de paginacion. */
static void fw_sintetico(void)
{
    fw_cab();
    uint32_t v[3] = { 77, 0x3cda2a2c, 0 };
    uint8_t b[16];
    for (int i = 0; i < 3; i++) iwl_p32(b + 4 * i, v[i]);
    fw_tlv(IWL_TLV_FW_VERSION, b, 12, true);
    uint8_t cv[12] = { 1, 0, 99, 6,  2, 0xc, 1, 4,  0, 0xc, 1, 0 };
    fw_tlv(IWL_TLV_CMD_VERSIONS, cv, 12, true);
    iwl_p32(b, 1); iwl_p32(b + 4, 1u << 16);
    fw_tlv(IWL_TLV_API_CHANGES, b, 8, true);
    iwl_p32(b, 0); iwl_p32(b + 4, 1u << 1);
    fw_tlv(IWL_TLV_CAPAS, b, 8, true);
    iwl_p32(b, 0x00001234u);
    fw_tlv(IWL_TLV_PHY_SKU, b, 4, true);
    fw_tlv(0x1000008, "desconocido", 11, true);            /* TLV que no se conoce: se salta */
    fw_sec(0x433000, 5, 0xa1);                              /* LMAC */
    fw_sec(0x800000, 8, 0xa2);
    fw_sec(IWL_SEP_CPU1_CPU2, 0, 0);
    fw_sec(0x0, 7, 0xb1);                                   /* UMAC */
    fw_sec(0x8000, 8, 0xb2);
    fw_sec(0x10000, 3, 0xb3);
    fw_sec(IWL_SEP_PAGING, 0, 0);
    fw_sec(0x20000, 8, 0xc1);                               /* paginacion */
    fw_sec(0x28000, 8, 0xc2);
    fw_tlv(IWL_TLV_IML, "IMLIMLIML", 9, false);             /* el ultimo, sin relleno (se acepta) */
}

static void fase_a(void)
{
    /* variantes (por el ID PCI y los registros, como iwx_attach) */
    iwl_variante_t v;
    const char *m = "";
    check(iwl_escolher_variante(0xa0f0, 0x351, 0x0010a100, &v, &m) == 0 && strcmp(v.fw, IWL_FW_QUZ_HR) == 0 &&
          v.familia == IWL_FAM_22000 && v.integrada && v.max_tfd == 256 && v.umac_prph == 0,
          "a0f0 con QuZ y radio HR: AX201, firmware QuZ-a0-hr-b0-77, CNVi");
    check(iwl_escolher_variante(0x34f0, 0x332, 0x0010a100, &v, &m) == 0 && strcmp(v.fw, IWL_FW_QUC_HR) == 0, "Qu paso C: Qu-c0-hr-b0");
    check(iwl_escolher_variante(0x02f0, 0x331, 0x0010c000, &v, &m) == 0 && strcmp(v.fw, IWL_FW_QUB_HR) == 0, "Qu paso B: Qu-b0-hr-b0");
    check(iwl_escolher_variante(0x2725, 0x420, 0x0010d000, &v, &m) == 0 && strcmp(v.fw, IWL_FW_TY_GF) == 0 && v.pnvm &&
          v.familia == IWL_FAM_AX210 && !v.integrada && v.umac_prph == 0x300000 && v.max_tfd == 65536,
          "2725 con Ty y GF: AX210, ty-a0-gf-a0-77 + PNVM, PRPH de la UMAC en +0x300000");
    check(iwl_escolher_variante(0x2725, 0x370, 0x0010d000, &v, &m) < 0, "2725 con MAC So: no (todavia)");
    check(iwl_escolher_variante(0xa0f0, 0x351, 0x00105000, &v, &m) < 0, "AX201 con radio JF: no (sin su firmware)");
    check(iwl_escolher_variante(0xa0f0, 0xffffffffu, 0, &v, &m) < 0 && strstr(m, "no responde"), "CSR_HW_REV a unos: la tarjeta no responde");
    check(iwl_escolher_variante(0x2723, 0x340, 0x0010a000, &v, &m) < 0, "AX200 (2723): no (todavia)");
    check(iwl_escolher_variante(0x51f0, 0x370, 0x0010d000, &v, &m) < 0, "familia So (51f0): no (todavia)");

    /* firmware TLV */
    iwl_fw_t f;
    const char *e = "";
    fw_sintetico();
    int r = iwl_fw_analisar(fwbin, nfw, &f, &e);
    if (r) printf("  (error: %s)\n", e);
    check(r == 0 && f.nsec == 9 && f.n_lmac == 2 && f.n_umac == 3 && f.n_paging == 2, "firmware sintetico: 9 secciones, LMAC 2, UMAC 3, paginacion 2");
    check(f.versao[0] == 77 && f.versao[1] == 0x3cda2a2c && f.alive_ver == 6 && f.nvm_info_ver == 4, "FW_VERSION 77 y versiones de ALIVE (6) y NVM_GET_INFO (4)");
    check(f.api_nvm_v4 && f.capa_lar && f.phy_sku == 0x1234 && f.n_ignorados == 1, "API de NVM v4, LAR, PHY_SKU y un TLV desconocido saltado");
    check(f.iml_tam == 9 && memcmp(fwbin + f.iml_ini, "IMLIMLIML", 9) == 0, "IML sin relleno al final");
    check(f.sec[0].tam == 5 && fwbin[f.sec[0].ini] == 0xa1 && f.sec[iwl_secao_umac(&f, 2)].devoff == 0x10000 &&
          fwbin[f.sec[iwl_secao_paging(&f, 1)].ini] == 0xc2, "datos y direcciones de cada seccion en su sitio");
    check(strncmp(f.texto, "release/prueba", 14) == 0, "el texto de la cabecera");
    check(iwl_secao_eh_paging(&f, 7) && !iwl_secao_eh_paging(&f, 5), "se distinguen las de paginacion (no se liberan tras ALIVE)");
    uint8_t mal[4096];
    memcpy(mal, fwbin, nfw);
    iwl_p32(mal + 4, 0x12345678);
    check(iwl_fw_analisar(mal, nfw, &f, &e) < 0, "magia mala: rechazado");
    memcpy(mal, fwbin, nfw);
    iwl_p32(mal + IWL_TLV_CAB + 4, 100000);
    check(iwl_fw_analisar(mal, nfw, &f, &e) < 0 && strstr(e, "se sale"), "TLV que se sale del fichero: rechazado");
    check(iwl_fw_analisar(fwbin, 40, &f, &e) < 0, "fichero corto: rechazado");
    fw_cab();
    fw_sec(0x433000, 5, 1);
    check(iwl_fw_analisar(fwbin, nfw, &f, &e) < 0, "sin separador ni UMAC: rechazado");
    fw_cab();
    for (int i = 0; i < 70; i++) fw_sec(0x1000 * (uint32_t)i, 1, 1);
    fw_sec(IWL_SEP_CPU1_CPU2, 0, 0);
    fw_sec(0, 1, 1);
    check(iwl_fw_analisar(fwbin, nfw, &f, &e) < 0 && strstr(e, "caben"), "mas de 64 LMAC: rechazado");

    /* context info de la 22000 y gen3 de la AX210 */
    fw_sintetico();
    iwl_fw_analisar(fwbin, nfw, &f, &e);
    uint64_t fis[IWL_MAX_SECOES];
    for (uint32_t i = 0; i < f.nsec; i++) fis[i] = 0x100000u + 0x1000u * i;
    iwl_ctxt_dir_t a = { 0x200000, 0x201000, 0x202000, 0x203000, 0x204000, 0x205000, 0x0351 };
    static uint8_t ci[IWL_CTXT_TAM], c3[IWL_CTXT3_TAM], ps[IWL_SCRATCH_TAM];
    iwl_ctxt_montar(ci, &a, &f, fis);
    check(iwl_le16(ci) == 0x351 && iwl_le16(ci + 4) == IWL_CTXT_TAM / 4, "context info: mac_id y tamano en palabras (448)");
    check(iwl_le32(ci + 8) == 0x990, "context info: TFD largo, RX de 512 (9), RB de 4 KB = 0x990");
    check(iwl_le32(ci + 24) == 0x200000 && iwl_le32(ci + 32) == 0x201000 && iwl_le32(ci + 40) == 0x202000, "context info: colas RX libre, usada y estado");
    check(iwl_le32(ci + 48) == 0x203000 && ci[56] == 5, "context info: cola de comandos y su tamano (5 = 256 TFD)");
    check(iwl_le32(ci + 192) == fis[3] && iwl_le32(ci + 192 + 16) == fis[5] && iwl_le32(ci + 192 + 512) == fis[0] &&
          iwl_le32(ci + 192 + 520) == fis[1] && iwl_le32(ci + 192 + 1024) == fis[7] && iwl_le32(ci + 192 + 1032) == fis[8] &&
          iwl_le32(ci + 192 + 24) == 0, "context info: listas UMAC, LMAC y paginacion (saltando los separadores)");
    iwl_ctxt3_montar(c3, ps, &a, &f, fis);
    check(iwl_le32(ps + 8) == 0x000f0000u && iwl_le32(ps + 48) == 0x200000 && iwl_le32(ps + 124) == fis[3] &&
          iwl_le32(ps + 124 + 512) == fis[0], "prph scratch: RB 4 KB + MTR + 256 B, cola libre y listas en +124");
    check(iwl_le32(c3 + 8) == 0x204000 && iwl_le32(c3 + 88) == 0x205000 && iwl_le32(c3 + 96) == IWL_SCRATCH_TAM &&
          iwl_le32(c3 + 52) == 0x203000 && iwl_le32(c3 + 60) == 0x201000 && iwl_le16(c3 + 68) == 5 && iwl_le16(c3 + 70) == 9 &&
          iwl_le32(c3 + 24) == 0x204000 + 2048, "context info gen3: prph_info, scratch (1660), MTR/MCR y sus tamanos");

    /* descriptores de la RX */
    uint8_t d[64];
    iwl_rx_desc(d, false, 3, 0x7654000);
    check(iwl_le32(d + 24) == 0x7654003, "RX 22000: direccion | indice");
    iwl_rx_desc(d, true, 2, 0x7654000);
    check(iwl_le16(d + 32) == 2 && iwl_le32(d + 40) == 0x7654000, "RX AX210: rbid y direccion");

    /* comandos y TFD */
    uint8_t slot[IWL_CMD_SLOT], tfd[IWL_TFD_TAM];
    uint32_t dado = IWL_INIT_NVM;
    uint32_t t = iwl_cmd_montar(slot, IWL_INIT_EXT_CFG, 7, &dado, 4);
    check(t == 12 && slot[0] == 3 && slot[1] == 2 && slot[2] == 7 && slot[3] == 0 && iwl_le16(slot + 4) == 4 && iwl_le32(slot + 8) == 2,
          "INIT_EXTENDED_CFG: cabecera ancha (orden 3, grupo 2, idx, qid 0, 4 bytes) + INIT_NVM");
    iwl_cmd_montar(slot, IWL_REPLY_ERROR, 0, 0, 0);
    check(slot[1] == IWL_GRUPO_LONGO, "una orden del grupo 0 sale por el grupo LONGO (iwx)");
    iwl_tfd_montar(tfd, 0x300040, 28);
    check(iwl_le16(tfd) == 2 && iwl_le16(tfd + 2) == 20 && iwl_le32(tfd + 4) == 0x300040 && iwl_le16(tfd + 12) == 8 &&
          iwl_le32(tfd + 14) == 0x300054, "TFD de 28 bytes: 20 en el primer bloque y 8 en el segundo");
    iwl_tfd_montar(tfd, 0x300040, 12);
    check(iwl_le16(tfd) == 1 && iwl_le16(tfd + 2) == 12, "TFD de 12 bytes: un bloque");

    /* cola RX simulada: ALIVE v6, la respuesta de NVM_GET_INFO y el fin */
    static uint8_t rb[IWL_RBUF];
    memset(rb, 0, sizeof rb);
    iwl_p32(rb, 4 + IWL_ALIVE_V6);
    rb[4] = 0x01; rb[5] = 0; rb[6] = 0; rb[7] = 0x80;
    uint8_t *al = rb + 8;
    iwl_p16(al, IWL_ALIVE_OK);
    iwl_p32(al + 4, 77); iwl_p32(al + 8, 0x3cda2a2c);
    iwl_p32(al + 20, 0x80455e3c);
    iwl_p32(al + 100, 77); iwl_p32(al + 104, 0x3cda2a2c); iwl_p32(al + 108, 0xc0201234);
    iwl_p32(al + 116, 0x11); iwl_p32(al + 120, 0x22); iwl_p32(al + 124, 0x33);
    uint32_t o2 = 192;   /* 8 + 144 = 152, alineado a 64 */
    iwl_p32(rb + o2, 4 + IWL_NVM_V4_TAM);
    rb[o2 + 4] = 0x02; rb[o2 + 5] = 0x0c; rb[o2 + 6] = 5; rb[o2 + 7] = 0;
    uint8_t *nv = rb + o2 + 8;
    iwl_p16(nv + 4, 0x0a1d); nv[7] = 1;
    iwl_p32(nv + 8, IWL_SKU_24 | IWL_SKU_52 | IWL_SKU_11N | IWL_SKU_11AC | IWL_SKU_11AX);
    iwl_p32(nv + 12, 3); iwl_p32(nv + 16, 3); iwl_p32(nv + 20, 1);
    for (int i = 0; i < 37; i++) iwl_p32(nv + 28 + 4 * i, 0x0f);
    iwl_p32(rb + 704, IWL_RX_INVALIDO);
    iwl_pacote_t p;
    uint32_t off = iwl_pacote_ler(rb, IWL_RBUF, 0, &p);
    iwl_alive_t al_;
    check(off == 192 && p.id == IWL_ALIVE && (p.qid & 0x80) && p.ndados == IWL_ALIVE_V6, "paquete 1: ALIVE (notificacion) de 144 bytes; el siguiente en 192");
    check(iwl_alive_ler(p.dados, p.ndados, 6, &al_) && al_.estado == IWL_ALIVE_OK && al_.versao == 6 && al_.umac_maior == 77 &&
          al_.umac_err == 0xc0201234 && al_.lmac_err == 0x80455e3c && al_.sku[2] == 0x33, "ALIVE v6: 0xCAFE, versiones, tablas de error y SKU");
    check(!iwl_alive_ler(p.dados, 100, 6, &al_), "ALIVE de tamano raro: no se acepta");
    check(iwl_alive_ler(p.dados, IWL_ALIVE_V4, 0, &al_) && al_.versao == 4 && al_.sku[0] == 0, "ALIVE v4 (firmware viejo, por el tamano)");
    off = iwl_pacote_ler(rb, IWL_RBUF, off, &p);
    check(off == 704 && p.id == IWL_NVM_GET_INFO && !(p.qid & 0x80) && p.idx == 5 && p.ndados == IWL_NVM_V4_TAM,
          "paquete 2: respuesta de NVM_GET_INFO a la orden 5 (468 bytes)");
    iwl_nvm_t nvm;
    check(iwl_nvm_ler(p.dados, p.ndados, true, &nvm) && nvm.versao == 0x0a1d && nvm.n_mac == 1 && (nvm.sku & IWL_SKU_11AX) &&
          nvm.tx == 3 && nvm.rx == 3 && nvm.lar == 1 && nvm.canais == 37, "NVM simulada v4: version, SKU (2,4+5, 11n/ac/ax), antenas, LAR, 37 canales");
    check(!iwl_nvm_ler(p.dados, p.ndados, false, &nvm), "NVM v4 leida como v3: tamano erroneo, rechazada");
    check(iwl_pacote_ler(rb, IWL_RBUF, off, &p) == 0, "paquete 3: el marcador 0x55550000 termina el bufer");
    memset(rb, 0, 16);
    check(iwl_pacote_ler(rb, IWL_RBUF, 0, &p) == 0, "bufer a ceros: nada");
    iwl_p32(rb, 0x3fff); rb[4] = 1;
    check(iwl_pacote_ler(rb, 1000, 0, &p) == 0, "tamano que se sale del bufer: nada");
    check(iwl_mesmo_cmd(IWL_REPLY_ERROR, IWL_ID(IWL_GRUPO_LONGO, 2)) && !iwl_mesmo_cmd(IWL_NVM_GET_INFO, IWL_INIT_EXT_CFG), "respuestas del grupo LONGO");

    /* MAC de los CSR y otros calculos */
    uint8_t mac[6];
    iwl_mac_de_csr(0x0011d5a1, 0x0000b2c3, mac);
    check(mac[0] == 0x00 && mac[1] == 0x11 && mac[2] == 0xd5 && mac[3] == 0xa1 && mac[4] == 0xb2 && mac[5] == 0xc3, "MAC desde ADDR0/ADDR1 (orden de iwx)");
    check(iwl_mac_valida(mac), "MAC unicast valida");
    uint8_t res[6] = { 0x02, 0xcc, 0xaa, 0xff, 0xee, 0x00 }, cero[6] = { 0 }, multi[6] = { 1, 2, 3, 4, 5, 6 };
    check(!iwl_mac_valida(res) && !iwl_mac_valida(cero) && !iwl_mac_valida(multi), "MAC reservada, a cero o multicast: no valen");
    check(iwl_prph_endereco(0xa03458, false) == 0x03003458u && iwl_prph_endereco(0xa05c44 + 0x300000, true) == 0x03d05c44u,
          "direccion PRPH: mascara de 20 bits (22000) o 24 (AX210) y los bits 24-25");
    check(iwl_nic_config(0xffffffffu, 0x351, 0x0000002a) == ((0xffffffffu & ~0xff0fu) | (1u << 2) | (2u << 10) | (2u << 14) | (2u << 12)),
          "nic_config: paso de la MAC y tipo/paso/guion de la radio");

    /* fase B: perfil de canales de la NVM, orden de búsqueda pasiva y tramas recibidas */
    iwl_nvm_ler(nv, IWL_NVM_V4_TAM, true, &nvm);   /* la NVM simulada otra vez (la prueba v3 la dejó a cero) */
    check(nvm.nperfil == 110 && (nvm.perfil[0] & IWL_CANAL_VALIDO) && iwl_canal_nvm(0) == 1 && iwl_canal_nvm(14) == 36 &&
          iwl_canal_nvm(50) == 181 && iwl_canal_nvm(60) == 0, "perfil de canales: 110 entradas, 1..14, 36..181, 6 GHz sin número");
    uint8_t lc[IWL_SC_MAX_CANAIS];
    uint32_t nlc = iwl_canais_busca(&nvm, lc, IWL_SC_MAX_CANAIS);
    check(nlc == 37 && lc[0] == 1 && lc[13] == 14 && lc[14] == 36, "canales a buscar: los 37 válidos de la NVM simulada (2,4 y 5 GHz)");
    nvm.sku &= ~IWL_SKU_52;
    check(iwl_canais_busca(&nvm, lc, IWL_SC_MAX_CANAIS) == 14, "sin 5 GHz en la SKU: solo los 14 de 2,4 GHz");
    nvm.sku |= IWL_SKU_52;
    static uint8_t sc[IWL_SCAN_TAM];
    uint8_t mm[6] = { 0, 0x11, 0x22, 0x33, 0x44, 0x55 };
    check(iwl_scan_montar(sc, lc, nlc, true, mm) == 1940, "orden de búsqueda: 1940 bytes (iwx_scan_req_umac_v14)");
    check((iwl_le16(sc + IWL_SC_GEN_FLAGS) & IWL_SCAN_PASSIVA) && sc[IWL_SC_CH_COUNT] == 37 && sc[IWL_SC_PAS_DWELL] == 110 &&
          sc[IWL_SC_CH_CFG + 4] == 1 && sc[IWL_SC_CH_CFG + 5] == 1 && sc[IWL_SC_CH_CFG + 8 * 14 + 4] == 36 && sc[IWL_SC_CH_CFG + 8 * 14 + 5] == 0,
          "búsqueda pasiva, 37 canales con su banda (2,4 = 1, 5 = 0), 110 TU por canal");
    check(sc[IWL_SC_PERIODIC + 2] == 1 && iwl_le16(sc + IWL_SC_PREQ + 2) == 26 && sc[IWL_SC_PREQ_BUF] == 0x40 && sc[IWL_SC_PREQ_BUF + 10] == 0 &&
          sc[IWL_SC_PREQ_BUF + 11] == 0x11, "un solo pase; solicitud de sondeo mínima con nuestra MAC");
    iwl_scan_montar(sc, lc, nlc, false, mm);
    check(sc[IWL_SC_CH_CFG + 4] == 1 && sc[IWL_SC_CH_CFG + 5] == 1 && iwl_le16(sc + IWL_SC_CH_CFG + 6) == 0, "formato v1 del canal (sin banda)");
    uint8_t mp[256];
    memset(mp, 0, sizeof mp);
    iwl_p16(mp, 40); iwl_p32(mp + 12, IWL_MPDU_CRC_OK | IWL_MPDU_OVR_OK);
    mp[32] = 55; mp[33] = 0; mp[34] = 6;
    mp[48] = 0x80;   /* baliza */
    const uint8_t *qq; uint8_t cn; int dbm; bool pad;
    uint32_t nq = iwl_mpdu_ler(mp, 48 + 40, false, &qq, &cn, &dbm, &pad);
    check(nq == 40 && qq == mp + 48 && cn == 6 && dbm == -55 && !pad, "trama recibida (22000): 40 bytes en +48, canal 6, -55 dBm");
    iwl_p16(mp, 40); memset(mp + 32, 0, 3); mp[40] = 70; mp[41] = 60; mp[42] = 149; mp[3] = IWL_MPDU_PAD;
    nq = iwl_mpdu_ler(mp, 64 + 40, true, &qq, &cn, &dbm, &pad);
    check(nq == 40 && qq == mp + 64 && cn == 149 && dbm == -60 && pad, "trama recibida (AX210): +64, canal 149, la mejor antena, con relleno");
    iwl_p32(mp + 12, IWL_MPDU_OVR_OK);
    check(iwl_mpdu_ler(mp, 64 + 40, true, &qq, &cn, &dbm, &pad) == 0, "trama con CRC malo: descartada");
    iwl_p32(mp + 12, 3); iwl_p16(mp, 200);
    check(iwl_mpdu_ler(mp, 64 + 40, true, &qq, &cn, &dbm, &pad) == 0, "trama más larga que el paquete: descartada");

    /* fase C: órdenes de la conexión (desplazamientos comprobados con offsetof sobre if_iwxreg.h) */
    static uint8_t cb[2100];
    uint8_t ap[6] = { 0xa0, 0xb1, 0xc2, 0xd3, 0xe4, 0xf5 };
    check(iwl_phy_montar(cb, IWL_ACAO_ADD, 6, false, true, 3) == 28 && iwl_le32(cb + 4) == 1 && cb[8] == 1 && cb[9] == 6 && iwl_le32(cb + 16) == 0,
          "PHY_CONTEXT v3/v4: canal 6, banda 2,4 (1), 20 MHz; con RLC v2 sin rxchain_info");
    check(iwl_phy_montar(cb, IWL_ACAO_ADD, 36, true, false, 3) == 32 && iwl_le32(cb + 8) == 36 && cb[12] == 0 &&
          iwl_le32(cb + 20) == ((3u << 1) | (1u << 10) | (1u << 12)), "PHY_CONTEXT UHB: canal de 32 bits, banda 5 (0); rxchain_info sin RLC v2");
    check(iwl_rlc_montar(cb, 3) == 32 && iwl_le32(cb + 4) == ((3u << 1) | (1u << 10) | (1u << 12)), "RLC_CONFIG: cadenas válidas, 1 estática y 1 dinámica");
    check(iwl_mac_montar(cb, IWL_ACAO_ADD, mm, ap, 6, false, 0, 100, false, false) == 148 && iwl_le32(cb + 8) == 5 && !memcmp(cb + 16, mm, 6) &&
          !memcmp(cb + 24, ap, 6) && iwl_le32(cb + 52) == ((1u << 2) | (1u << 6)) && iwl_le32(cb + 100) == 0 && iwl_le32(cb + 116) == 100,
          "MAC_CONTEXT: estación BSS, nuestra MAC, BSSID, grupo y balizas, sin asociar, intervalo 100");
    check(iwl_le16(cb + 60 + 8 * 2) == 15 && cb[60 + 8 * 2 + 4] == 3 && cb[60 + 8 * 2 + 5] == 4 && iwl_le16(cb + 60 + 8 * 4 + 6) == 47 * 32,
          "MAC_CONTEXT: EDCA por omisión (BE en el FIFO 2: CWmin 15, AIFSN 3; VO con TXOP)");
    iwl_mac_montar(cb, IWL_ACAO_MODIFY, mm, ap, 6, true, 0xc005, 100, true, true);
    check(iwl_le32(cb + 100) == 1 && iwl_le32(cb + 136) == 5 && iwl_le32(cb + 44) == (1u << 5) && iwl_le32(cb + 48) == (1u << 4),
          "MAC_CONTEXT asociada: AID sin los bits altos, preámbulo y ranura cortos");
    check(iwl_binding_montar(cb, IWL_ACAO_ADD, 0) == 28 && iwl_le32(cb + 8) == 0 && iwl_le32(cb + 12) == 0xffffffffu && iwl_le32(cb + 24) == 0,
          "BINDING: MAC 0, las otras dos inválidas, LMAC 2,4");
    check(iwl_sta_montar(cb, false, ap) == 48 && cb[0] == 0 && !memcmp(cb + 8, ap, 6) && iwl_le32(cb + 24) == ((3u << 26) | (3u << 28)),
          "ADD_STA: añadir el punto de acceso como estación 0");
    iwl_sta_montar(cb, true, ap);
    check(cb[0] == 1 && cb[8] == 0, "ADD_STA modificar: sin dirección");
    check(iwl_fila_montar(cb, true, 0x123000, 0x456000) == 24 && cb[1] == 15 && iwl_le16(cb + 2) == 1 && iwl_le32(cb + 4) == 5 &&
          iwl_le32(cb + 8) == 0x123000 && iwl_le32(cb + 16) == 0x456000, "SCD_QUEUE_CFG v0: TID 15, 256 TFD, tabla de bytes y TFD");
    check(iwl_sessao_montar(cb, IWL_ACAO_ADD, 900) == 24 && iwl_le32(cb + 12) == 900, "SESSION_PROTECTION: 900 TU");
    check(iwl_sf_montar(cb) == 92 && iwl_le32(cb) == 1 && iwl_le32(cb + 12) == 1000000 && iwl_le32(cb + 52 + 16) == 10016, "SF_CFG: lleno, temporizadores");
    check(iwl_mcast_montar(cb, ap) == 12 && cb[0] == 1 && cb[3] == 1 && !memcmp(cb + 4, ap, 6), "MCAST_FILTER: pasa todo");
    check(iwl_tlc_montar(cb, false, 0, 6) == 28 && cb[5] == 0 && iwl_le16(cb + 10) == 0x0fff && iwl_le16(cb + 24) == 2346, "TLC: legadas en 2,4 GHz");
    iwl_tlc_montar(cb, true, 0xff, 36);
    check(cb[5] == 1 && iwl_le16(cb + 10) == 0x0ff0 && iwl_le16(cb + 12) == 0xff && iwl_le16(cb + 24) == 3839, "TLC: HT MCS 0-7 en 5 GHz");
    uint8_t fr[100];
    memset(fr, 0, sizeof fr);
    fr[0] = 0xb0;   /* autenticación */
    uint32_t hl;
    uint32_t nc = iwl_tx_montar(cb, 7, fr, 30, true, false, 6, &hl);
    check(nc == 48 && hl == 24 && cb[0] == 0x1c && cb[2] == 7 && cb[3] == 1 && iwl_le16(cb + 4) == 30 && iwl_le16(cb + 6) == (12u << 8) &&
          iwl_le32(cb + 8) == (IWL_TX_ENCRYPT_DIS | IWL_TX_RATE_CMD) && iwl_le32(cb + 20) == (1u << 14) && cb[24] == 0xb0,
          "TX de gestión: cabecera estrecha, 30 bytes, cabecera de 24 (12 palabras), tasa fija CCK 1 Mb/s antena A");
    fr[0] = 0x88;   /* datos QoS: cabecera de 26, relleno de 2 */
    nc = iwl_tx_montar(cb, 8, fr, 60, false, true, 36, &hl);
    check(nc == 52 && hl == 26 && iwl_le16(cb + 6) == ((13u << 8) | (1u << 13)) && iwl_le32(cb + 8) == (IWL_TX_ENCRYPT_DIS | IWL_TX_HIGH_PRI) &&
          iwl_le32(cb + 20) == 0, "TX de datos QoS (EAPOL): cabecera de 26 con relleno, prioridad alta, tasa del firmware");
    uint8_t tf[IWL_TFD_TAM];
    check(iwl_tfd_tx(tf, 0x500000, 48, 0x500030, 6) == 3 && iwl_le16(tf + 2) == 20 && iwl_le16(tf + 12) == 28 && iwl_le32(tf + 14) == 0x500014 &&
          iwl_le16(tf + 22) == 6 && iwl_le32(tf + 24) == 0x500030, "TFD de una trama: 20 + resto de la orden + cuerpo");
    check(iwl_bc_ent(30, 3) == 8 && iwl_bc_ent(1500, 3) == 375, "tabla de bytes: palabras de 4 y un trozo de 64 del TFD");
    fr[0] = 0x08; fr[1] = 0x03;
    check(iwl_cab80211(fr) == 30, "cabecera de datos con cuatro direcciones: 30");

    /* el firmware de verdad, si esta (input_share, no va en git) */
    const char *rutas[] = { "input_share/firmware/iwlwifi/" IWL_FW_QUZ_HR, "input_share/firmware/iwlwifi/" IWL_FW_TY_GF };
    for (int k = 0; k < 2; k++) {
        FILE *fp = fopen(rutas[k], "rb");
        if (!fp) { printf("VAL sin %s (se salta)\n", rutas[k]); continue; }
        static uint8_t big[4 << 20];
        size_t n = fread(big, 1, sizeof big, fp);
        fclose(fp);
        static iwl_fw_t g;
        int rr = iwl_fw_analisar(big, (uint32_t)n, &g, &e);
        check(rr == 0 && g.versao[0] == 77 && g.alive_ver == 6 && g.api_nvm_v4 && g.n_lmac && g.n_umac && g.n_paging &&
              (k == 0 ? g.iml_tam == 0 : g.iml_tam > 0), k == 0 ? "QuZ-a0-hr-b0-77 de verdad: se entiende, sin IML" : "ty-a0-gf-a0-77 de verdad: se entiende, con IML");
        printf("VAL %s: %u secciones (LMAC %u UMAC %u pag %u), IML %u, ALIVE v%u, NVM v%u\n", rutas[k], g.nsec, g.n_lmac, g.n_umac,
               g.n_paging, g.iml_tam, g.alive_ver, g.nvm_info_ver);
    }
}

int main(void)
{
    /* catalogo: Intel iwlwifi reconocida, sin driver */
    const wpci_chip_t *c = wpci_buscar(0x8086, 0xa0f0);
    check(c && c->fam == WPCI_FAM_INTEL_IWL, "8086:a0f0 (AX201 Tiger Lake) esta en el catalogo como iwlwifi");
    check(c && c->estado == WPCI_ESTADO_IDENTIFICADA && strstr(c->nome, "AX201") != NULL, "8086:a0f0 es AX201, sin driver");
    check(wpci_buscar(0x8086, 0x2723) && wpci_buscar(0x8086, 0x2723)->fam == WPCI_FAM_INTEL_IWL, "8086:2723 (AX200 PCIe) en el catalogo");
    check(wpci_buscar(0x8086, 0x2725) && wpci_buscar(0x8086, 0x2725)->fam == WPCI_FAM_INTEL_IWL, "8086:2725 (AX210 PCIe) en el catalogo");
    check(wpci_buscar(0x8086, 0x15fb) == NULL, "8086:15fb (Ethernet I219 del mismo portatil) no es Wi-Fi");
    int intel = 0, activas = 0;
    for (int i = 0; i < WPCI_N_CATALOGO; i++) {
        if (wpci_catalogo[i].fabricante == WPCI_V_INTEL) intel++;
        if (wpci_catalogo[i].fabricante == WPCI_V_INTEL && wpci_catalogo[i].estado == WPCI_ESTADO_ACTIVO) activas++;
    }
    check(intel == 9, "nueve IDs Intel iwlwifi en el catalogo");
    check(activas == 0, "ninguna Intel iwlwifi marcada con driver (D516: solo reconocimiento)");
    printf("VAL intel %d\n", intel);

    /* CSR_HW_REV: el valor crudo de una AX201 Tiger Lake es 0x351 (tipo 0x35 = QuZ, paso en los bits 1-0) */
    iwl_rev_t r = iwl_decodificar_rev(0x00000351u);
    check(r.tipo == IWL_TIPO_QUZ && r.paso == 0 && r.guion == 1, "CSR_HW_REV 0x351: QuZ, paso B en los bits 1-0");
    r = iwl_decodificar_rev(0x00000420u);
    check(r.tipo == IWL_TIPO_TY, "CSR_HW_REV 0x420: Ty (AX210)");
    r = iwl_decodificar_rev(0x00003b53u);   /* tipo 0x3b5: sin nombre, pero sin tocar los bits de los lados */
    check(r.tipo == 0x3b5 && r.paso == 0 && r.guion == 3, "CSR_HW_REV: el tipo sale de los bits 15-4");
    check(strstr(iwl_nome_mac(IWL_TIPO_QUZ), "AX201") != NULL, "tipo 0x35 se llama AX201");
    check(strcmp(iwl_nome_mac(0x7ff), "desconocida") == 0, "tipo desconocido se dice desconocido");

    /* CSR_HW_RF_ID: HR (0x0010a000) con paso y variante */
    iwl_rf_t f = iwl_decodificar_rf(0x0010a000u);
    check(f.tipo == 0x10a && f.paso == 0 && f.guion == 0 && f.variante == 0, "CSR_HW_RF_ID 0x0010a000: radio 10a");
    check(strcmp(iwl_nome_rf(f.tipo), "HR") == 0, "radio 10a se llama HR");
    f = iwl_decodificar_rf(0x0010a1f3u);
    check(f.paso == 1 && f.guion == 0xf && f.variante == 0x3, "CSR_HW_RF_ID: paso 11-8, guion 7-4, variante 3-0");
    check(strcmp(iwl_nome_rf(0x10d), "GF") == 0, "radio 10d se llama GF");

    /* los bits de MAC_ACCESS_REQ y del reloj no se solapan con el PCI_OWN */
    check((IWL_GP_MAC_ACCESS_REQ & IWL_GP_MAC_CLOCK_READY) == 0, "MAC_ACCESS_REQ y MAC_CLOCK_READY son bits distintos");
    check(IWL_HW_IF_PCI_OWN_SET == 0x00400000u, "PCI_OWN_SET es el bit 22 de CSR_HW_IF_CONFIG");
    printf("VAL rev %08x\n", 0x351u);
    fase_a();

    printf("%d comprobaciones, %d fallos\n", oks + falhas, falhas);
    if (falhas == 0) printf("TUDO OK\n");
    return falhas ? 1 : 0;
}
