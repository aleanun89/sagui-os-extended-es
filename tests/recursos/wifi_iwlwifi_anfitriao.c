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
    /* AX210: cada búfer trae UN paquete (iwl_rb_pacote) */
    check(iwl_rb_pacote(rb, &p) && p.id == IWL_ALIVE, "RX AX210: del búfer solo sale el primer paquete (el ALIVE)");
    /* U7411 (2026-12-20): en la 22000 un búfer puede traer un aviso y DETRÁS una trama; rx_atender lee todos los paquetes
     * y borra el búfer al acabar, así que tras lo de un uso nuevo solo hay ceros y no salen paquetes viejos */
    {
        static uint8_t b2[IWL_RBUF];
        memset(b2, 0, sizeof b2);
        iwl_p32(b2, 12); b2[4] = 0xf8; b2[5] = 0x05; b2[7] = 0x80;              /* BEACON_FILTER_IN_NOTIF, 8 bytes */
        iwl_p32(b2 + 64, 104); b2[64 + 4] = 0xc1; b2[64 + 7] = 0x80;            /* trama recibida, 100 bytes */
        uint32_t o = 0, n = 0, ids[4] = {0};
        while ((o = iwl_pacote_ler(b2, IWL_RBUF, o, &p)) != 0 && n < 4) ids[n++] = p.id;
        check(n == 2 && ids[0] == IWL_ID(5, 0xf8) && ids[1] == 0xc1, "RX 22000: aviso y trama en el mismo búfer, salen los dos");
        memset(b2, 0, sizeof b2);   /* lo que hace rx_atender al acabar */
        iwl_p32(b2, 12); b2[4] = 0xf8; b2[5] = 0x05; b2[7] = 0x80;
        o = 0; n = 0;
        while ((o = iwl_pacote_ler(b2, IWL_RBUF, o, &p)) != 0 && n < 4) n++;
        check(n == 1, "RX 22000: búfer borrado y vuelto a usar con un paquete: no sale la trama vieja de detrás");
    }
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
          iwl_le32(cb + 20) == ((3u << 1) | (2u << 10) | (2u << 12)), "PHY_CONTEXT UHB: canal de 32 bits, banda 5 (0); rxchain_info sin RLC v2 (dos cadenas)");
    check(iwl_phy_montar_v1(cb, IWL_ACAO_ADD, 2, false, 3, 3) == 36 && iwl_le32(cb + 4) == 1 && iwl_le32(cb + 8) == 0 && cb[16] == 1 &&
          cb[17] == 2 && iwl_le32(cb + 20) == 3u && iwl_le32(cb + 24) == ((3u << 1) | (1u << 10) | (1u << 12)) && iwl_le32(cb + 32) == 0,
          "PHY_CONTEXT v1/v2: 36 bytes, apply_time 0, canal 2 en 2,4 GHz, txchain y rxchain");
    check(iwl_phy_montar_v1(cb, IWL_ACAO_ADD, 36, true, 1, 1) == 40 && iwl_le32(cb + 16) == 36 && cb[20] == 0 && iwl_le32(cb + 24) == 1u,
          "PHY_CONTEXT v1/v2 UHB: canal de 32 bits (40 bytes)");
    check(iwl_phy_usa_v3(0) && iwl_phy_usa_v3(3) && iwl_phy_usa_v3(4) && !iwl_phy_usa_v3(1) && !iwl_phy_usa_v3(2),
          "PHY_CONTEXT: v3/v4 si el firmware dice 3-4 o nada; v1/v2 si dice 1-2");
    check(iwl_fila_montar_v3(cb, true, 0, 0x11223344aull, 0x55667788bull) == 36 && iwl_le32(cb) == 0 && iwl_le32(cb + 4) == 1 &&
          cb[8] == IWL_MGMT_TID && iwl_le32(cb + 12) == 0 && iwl_le32(cb + 16) == IWL_TX_CB && iwl_le32(cb + 20) == 0x1223344au &&
          iwl_le32(cb + 24) == 1 && iwl_le32(cb + 28) == 0x5667788bu && iwl_le32(cb + 32) == 5,
          "SCD_QUEUE_CONFIG v3 ADD: operación 0, estación 0 en la máscara, TID 15, cb_size, direcciones de 64 bits (36 bytes)");
    check(iwl_fila_montar_v3(cb, false, 0, 0, 0) == 36 && iwl_le32(cb) == 1 && iwl_le32(cb + 4) == 1 && iwl_le32(cb + 8) == IWL_MGMT_TID,
          "SCD_QUEUE_CONFIG v3 REMOVE: operación 1, máscara y TID de 32 bits");
    check(iwl_rlc_montar(cb, 3) == 32 && iwl_le32(cb + 4) == ((3u << 1) | (2u << 10) | (2u << 12)), "RLC_CONFIG: dos antenas válidas, dos cadenas (diversidad, como Linux)");
    check(iwl_rlc_montar(cb, 1) == 32 && iwl_le32(cb + 4) == ((1u << 1) | (1u << 10) | (1u << 12)), "RLC_CONFIG: una antena, una cadena");
    check(iwl_mac_montar(cb, IWL_ACAO_ADD, mm, ap, 6, false, 0, 100, false, false, 0) == 148 && iwl_le32(cb + 8) == 5 && !memcmp(cb + 16, mm, 6) &&
          !memcmp(cb + 24, ap, 6) && iwl_le32(cb + 52) == ((1u << 2) | (1u << 6)) && iwl_le32(cb + 100) == 0 && iwl_le32(cb + 116) == 100,
          "MAC_CONTEXT: estación BSS, nuestra MAC, BSSID, grupo y balizas, sin asociar, intervalo 100");
    check(iwl_le16(cb + 60 + 8 * 2) == 15 && cb[60 + 8 * 2 + 4] == 3 && cb[60 + 8 * 2 + 5] == 4 && iwl_le16(cb + 60 + 8 * 4 + 6) == 47 * 32,
          "MAC_CONTEXT: EDCA por omisión (BE en el FIFO 2: CWmin 15, AIFSN 3; VO con TXOP)");
    iwl_dtim_t dt = { 0x1122334455667788ull, 1000000u, 2, 3 };
    iwl_mac_montar(cb, IWL_ACAO_MODIFY, mm, ap, 6, true, 0xc005, 100, true, true, &dt);
    check(iwl_le32(cb + 100) == 1 && iwl_le32(cb + 136) == 5 && iwl_le32(cb + 44) == (1u << 5) && iwl_le32(cb + 48) == (1u << 4),
          "MAC_CONTEXT asociada: AID sin los bits altos, preámbulo y ranura cortos");
    check(iwl_le32(cb + 104) == 1000000u + 2u * 100u * 1024u && iwl_le32(cb + 108) == 0x55667788u + 2u * 100u * 1024u &&
          iwl_le32(cb + 112) == 0x11223344u && iwl_le32(cb + 140) == 1000000u && iwl_le32(cb + 124) == 300,
          "MAC_CONTEXT asociada con DTIM: dtim_time/dtim_tsf en el próximo DTIM (contador 2), llegada de la baliza, dtim_interval = bi x 3");
    iwl_mac_montar(cb, IWL_ACAO_MODIFY, mm, ap, 6, true, 5, 100, false, false, 0);
    check(iwl_le32(cb + 100) == 0 && iwl_le32(cb + 136) == 5 && (iwl_le32(cb + 52) & (1u << 6)) && iwl_le32(cb + 104) == 0 && iwl_le32(cb + 124) == 100,
          "MAC_CONTEXT sin DTIM conocido: no se marca asociada y deja pasar balizas (como Linux)");
    check(iwl_binding_montar(cb, IWL_ACAO_ADD, 0, true) == 28 && iwl_le32(cb + 8) == 0 && iwl_le32(cb + 12) == 0xffffffffu && iwl_le32(cb + 24) == 0,
          "BINDING: MAC 0, las otras dos inválidas, LMAC 2,4 (28 bytes con BINDING_CDB)");
    check(iwl_binding_montar(cb, IWL_ACAO_ADD, 1, false) == 24 && iwl_le32(cb + 20) == 0, "BINDING sin BINDING_CDB: 24 bytes (v1, sin lmac_id)");
    check(iwl_sta_montar(cb, false, ap) == 48 && cb[0] == 0 && !memcmp(cb + 8, ap, 6) && iwl_le32(cb + 24) == ((3u << 26) | (3u << 28)),
          "ADD_STA: añadir el punto de acceso como estación 0");
    iwl_sta_montar(cb, true, ap);
    check(cb[0] == 1 && cb[8] == 0, "ADD_STA modificar: sin dirección");
    check(iwl_fila_montar(cb, true, 0x123000, 0x456000) == 24 && cb[1] == 15 && iwl_le16(cb + 2) == 1 && iwl_le32(cb + 4) == 5 &&
          iwl_le32(cb + 8) == 0x123000 && iwl_le32(cb + 16) == 0x456000, "SCD_QUEUE_CFG v0: TID 15, 256 TFD, tabla de bytes y TFD");
    check(iwl_sessao_montar(cb, IWL_ACAO_ADD, 900) == 24 && iwl_le32(cb + 12) == 900, "SESSION_PROTECTION: 900 TU");
    check(iwl_sf_montar(cb) == 92 && iwl_le32(cb) == 1 && iwl_le32(cb + 12) == 1000000 && iwl_le32(cb + 52 + 16) == 10016, "SF_CFG: lleno, temporizadores");
    check(iwl_mcast_montar(cb, ap) == 12 && cb[0] == 1 && cb[3] == 1 && !memcmp(cb + 4, ap, 6), "MCAST_FILTER: pasa todo");
    check(iwl_tlc_montar(cb, 4, false, 0, 6, 3) == 28 && cb[5] == 0 && cb[6] == 3 && iwl_le16(cb + 10) == 0x0fff && iwl_le16(cb + 24) == 2346, "TLC v4: legadas en 2,4 GHz");
    iwl_tlc_montar(cb, 4, true, 0xff, 36, 3);
    check(cb[5] == 1 && iwl_le16(cb + 10) == 0x0ff0 && iwl_le16(cb + 12) == 0xff && iwl_le16(cb + 24) == 3839, "TLC v4: HT MCS 0-7 en 5 GHz");
    check(iwl_tlc_montar(cb, 3, true, 0xff, 6, 1) == 28 && cb[6] == 1 && iwl_le16(cb + 12) == 0xff && iwl_le16(cb + 20) == 3839 && iwl_le16(cb + 24) == 0,
          "TLC v3: max_mpdu_len en 20 (iwx_tlc_config_cmd_v3)");
    check(iwl_tlc_montar(cb, 2, false, 0, 6, 3) == 24 && iwl_tlc_montar(cb, 5, false, 0, 6, 3) == 0 && iwl_tlc_montar(cb, 1, false, 0, 6, 3) == 0,
          "TLC v2: 24 bytes; v1 y v5: no se montan");
    check(iwl_pm_montar(cb, 100, 3) == 40 && iwl_le16(cb + 4) == 0 && iwl_le16(cb + 6) == 25 && iwl_pm_montar(cb, 1000, 10) == 40 &&
          iwl_le16(cb + 6) == 30, "MAC_PM_POWER_TABLE: 40 bytes, sin ahorro, keep alive max(3 DTIM, 25 s)");
    uint8_t fr[100];
    memset(fr, 0, sizeof fr);
    fr[0] = 0xb0;   /* autenticación */
    uint32_t hl;
    uint32_t nc = iwl_tx_montar(cb, 7, fr, 30, true, false, 6, &hl, IWL_TXQ_DADOS, false, 2);
    check(nc == 48 && hl == 24 && cb[0] == 0x1c && cb[2] == 7 && cb[3] == 1 && iwl_le16(cb + 4) == 30 && iwl_le16(cb + 6) == (12u << 8) &&
          iwl_le32(cb + 8) == (IWL_TX_ENCRYPT_DIS | IWL_TX_RATE_CMD) && iwl_le32(cb + 20) == (1u << 14) && cb[24] == 0xb0,
          "TX de gestión: cabecera estrecha, 30 bytes, cabecera de 24 (12 palabras), tasa fija CCK 1 Mb/s antena A");
    fr[0] = 0x88;   /* datos QoS: cabecera de 26, relleno de 2 */
    nc = iwl_tx_montar(cb, 8, fr, 60, false, true, 36, &hl, IWL_TXQ_DADOS, false, 2);
    check(nc == 52 && hl == 26 && iwl_le16(cb + 6) == ((13u << 8) | (1u << 13)) && iwl_le32(cb + 8) == (IWL_TX_ENCRYPT_DIS | IWL_TX_HIGH_PRI) &&
          iwl_le32(cb + 20) == 0, "TX de datos QoS (EAPOL): cabecera de 26 con relleno, prioridad alta, tasa del firmware");
    nc = iwl_tx_montar(cb, 9, fr, 60, true, false, 36, &hl, 5, true, 2);
    check(nc == 60 && cb[3] == 5 && iwl_le16(cb + 6) == (IWL_TX_ENCRYPT_DIS | IWL_TX_RATE_CMD) && iwl_le32(cb + 8) == ((13u << 8) | (1u << 13)) &&
          iwl_le32(cb + 20) == ((1u << 14) | (1u << 8)) && cb[32] == 0x88, "TX gen3 (AX210): flags de 16 en 2, offload de 32 en 4, cabecera 802.11 en 28; OFDM 6 Mb/s");
    check(iwl_taxa_gestao(1, 6) == ((1u << 14) | (1u << 9) | 10u) && iwl_taxa_gestao(1, 36) == ((1u << 14) | 13u) &&
          iwl_taxa_gestao(2, 6) == (1u << 14) && iwl_taxa_gestao(2, 149) == ((1u << 14) | (1u << 8)),
          "tasa de gestión: formato 1 (PLCP 10 + CCK, PLCP 13) y formato 2 (índice 0, CCK/OFDM en los bits 8-10)");
    check(iwl_bc_ent_gen3(1500, 3) == 1500 && iwl_bc_ent_gen3(30, 7) == (30 | (1u << 14)), "tabla de bytes gen3 (AX210): bytes y trozos en los bits 14-15");
    /* baliza con TIM: marca de tiempo, intervalo, capacidad, SSID y TIM (contador 1, periodo 3) */
    uint8_t bz[64];
    memset(bz, 0, sizeof bz);
    bz[0] = 0x80;
    for (int i = 0; i < 8; i++) bz[24 + i] = (uint8_t)(0x10 + i);
    uint8_t ies[] = { 0, 3, 'a', 'b', 'c', 1, 1, 0x82, 5, 4, 1, 3, 0, 0 };
    memcpy(bz + 36, ies, sizeof ies);
    uint64_t tsf = 0; uint8_t dc = 0, dp = 0;
    check(iwl_baliza_tim(bz, 36 + sizeof ies, &tsf, &dc, &dp) && tsf == 0x1716151413121110ull && dc == 1 && dp == 3,
          "baliza: TSF de la trama y TIM (contador 1, periodo 3) tras SSID y tasas");
    check(!iwl_baliza_tim(bz, 36 + 9, &tsf, &dc, &dp), "baliza cortada antes del TIM: sin DTIM");
    bz[36 + 1] = 200;
    check(!iwl_baliza_tim(bz, 36 + sizeof ies, &tsf, &dc, &dp), "IE que se sale de la trama: sin DTIM (sin leer fuera)");
    bz[0] = 0x50;
    check(!iwl_baliza_tim(bz, 36 + sizeof ies, &tsf, &dc, &dp), "respuesta de sondeo: no es baliza");
    /* TIM con nuestro AID (U7411, 2026-12-20): ¿el AP nos guarda tramas creyéndonos dormidos? */
    {
        uint8_t tb[64];
        memset(tb, 0, sizeof tb);
        tb[0] = 0x80;
        /* TIM: contador 0, periodo 1, control de mapa 0x02 (N1 = 2: el mapa empieza en el octeto 2 = AID 16..), 2 octetos */
        uint8_t tim[] = { 0, 3, 'a', 'b', 'c', 5, 5, 0, 1, 0x02, 0x00, 0x08 };
        memcpy(tb + 36, tim, sizeof tim);
        uint32_t nt = 36 + sizeof tim;
        check(iwl_tim_aid(tb, nt, 27) == 1, "TIM: AID 27 (octeto 3, bit 3) marcado");
        check(iwl_tim_aid(tb, nt, 26) == 0 && iwl_tim_aid(tb, nt, 16) == 0, "TIM: otros AID del mapa sin marcar");
        check(iwl_tim_aid(tb, nt, 5) == 0 && iwl_tim_aid(tb, nt, 40) == 0, "TIM: AID fuera del mapa parcial = sin tramas");
        check(iwl_tim_aid(tb, nt, 0xC000 | 27) == 1, "TIM: los dos bits altos del AID de la asociación no cuentan");
        tb[36 + 6] = 40;
        check(iwl_tim_aid(tb, nt, 27) == -1, "TIM que se sale de la trama: -1 (sin leer fuera)");
        tb[36 + 6] = 5; tb[0] = 0x50;
        check(iwl_tim_aid(tb, nt, 27) == -1, "TIM: solo en balizas");
    }
    uint8_t ds[64];
    memset(ds, 0, sizeof ds);
    iwl_p32(ds + 36, 0xabcdef01u); iwl_p32(ds + 44, 0x12345678u);
    check(iwl_mpdu_gp2(ds, 48, false) == 0xabcdef01u && iwl_mpdu_gp2(ds, 64, true) == 0x12345678u && iwl_mpdu_gp2(ds, 30, false) == 0,
          "GP2 del descriptor de RX: 36 (22000), 44 (AX210)");
    uint8_t tf[IWL_TFD_TAM];
    check(iwl_tfd_tx(tf, 0x500000, 48, 0x500030, 6) == 3 && iwl_le16(tf + 2) == 20 && iwl_le16(tf + 12) == 28 && iwl_le32(tf + 14) == 0x500014 &&
          iwl_le16(tf + 22) == 6 && iwl_le32(tf + 24) == 0x500030, "TFD de una trama: 20 + resto de la orden + cuerpo");
    check(iwl_bc_ent(30, 3) == 8 && iwl_bc_ent(1500, 3) == 375, "tabla de bytes: palabras de 4 y un trozo de 64 del TFD");
    fr[0] = 0x08; fr[1] = 0x03;
    check(iwl_cab80211(fr) == 30, "cabecera de datos con cuatro direcciones: 30");

    /* tabla CMD_VERSIONS: búsqueda como Linux (grupo 0 = LONGO, 99 = desconocida, la primera entrada) */
    static iwl_fw_t tv;
    memset(&tv, 0, sizeof tv);
    const iwl_cmdver_t ent[] = { { 0x08, 1, 4, 0 }, { 0x17, 5, 3, 2 }, { 0x28, 1, 6, 0 }, { 0x0f, 5, 99, 0 }, { 0x08, 1, 1, 0 },
                                 { 0x01, 0, 99, 6 }, { 0x1c, 1, 8, 7 }, { 0x05, 3, 2, 0 } };
    memcpy(tv.cmdv, ent, sizeof ent);
    tv.n_cmdv = sizeof ent / sizeof ent[0];
    check(iwl_fw_cmd_ver(&tv, 0, 0x08, 0) == 4 && iwl_fw_cmd_ver(&tv, 1, 0x08, 0) == 4, "versión: grupo 0 se busca como LONGO; vale la primera entrada");
    check(iwl_fw_cmd_ver(&tv, 5, 0x0f, 7) == 7 && iwl_fw_cmd_anunciada(&tv, 5, 0x0f), "versión 99: se usa la de omisión, pero consta como anunciada");
    check(iwl_fw_cmd_ver(&tv, 5, 0x99, 3) == 3 && !iwl_fw_cmd_anunciada(&tv, 5, 0x99), "orden que no está: la de omisión");
    check(iwl_fw_notif_ver(&tv, 0, 0x01, 0) == 6 && iwl_fw_notif_ver(&tv, 1, 0x01, 0) == 0 && iwl_fw_notif_ver(&tv, 1, 0x1c, 0) == 7,
          "notificaciones: el grupo tal cual (ALIVE en el 0, TX en el 1)");
    iwl_ver_t vv = iwl_ordem_ver(&tv, IWL_O_PHY);
    check(vv.anunciada && vv.fw == 4 && vv.usada == 4 && vv.sabe, "PHY_CONTEXT v4: se sabe");
    vv = iwl_ordem_ver(&tv, IWL_O_MAC);
    check(vv.fw == 6 && !vv.sabe, "MAC_CONTEXT v6: el driver no la sabe (no se manda)");
    vv = iwl_ordem_ver(&tv, IWL_O_TLC);
    check(vv.anunciada && vv.fw == 0 && !vv.sabe, "TLC con versión 99: sin versión conocida no se monta");
    vv = iwl_ordem_ver(&tv, IWL_O_SESSAO);
    check(vv.fw == 2 && !vv.sabe, "SESSION_PROTECTION v2 (por enlace, API MLD): no se sabe");
    vv = iwl_ordem_ver(&tv, IWL_O_BINDING);
    check(!vv.anunciada && vv.usada == 1 && vv.sabe, "BINDING sin anunciar: v1 (como Linux)");
    vv = iwl_ordem_ver(&tv, IWL_O_SCDQ);
    check(vv.fw == 3 && vv.sabe, "SCD_QUEUE_CONFIG v3: se sabe");
    check(iwl_taxa_formato(&tv) == 1, "TX_CMD v8: tasa en formato 1 (PLCP) aunque la notificación sea v7 (manda la orden, como Linux)");
    tv.cmdv[6].ver = 99;
    check(iwl_taxa_formato(&tv) == 2, "TX_CMD sin versión y notificación v7: formato 2 (como iwx)");
    tv.cmdv[1].ver = 2;
    check(!iwl_ordem_ver(&tv, IWL_O_SCDQ).sabe, "SCD_QUEUE_CONFIG v2: no se sabe (iwx solo 0 o 3)");
    tv.n_cmdv = 0;
    vv = iwl_ordem_ver(&tv, IWL_O_SCDQ);
    check(!vv.anunciada && vv.usada == 0 && vv.sabe, "sin tabla: SCD_QUEUE_CONFIG = la orden antigua");
    check(iwl_ordem_ver(&tv, IWL_O_PHY).usada == 1, "sin tabla: PHY_CONTEXT v1 (Linux)");
    check(sizeof(iwl_ordens) / sizeof(iwl_ordens[0]) == IWL_O_N && iwl_ordens[IWL_O_N - 1].nome, "cada orden tiene su fila");
    /* el TLV troceado por iwl_fw_analisar: las entradas se guardan todas en orden */
    fw_cab();
    { uint8_t b[16]; uint32_t vf[3] = { 77, 1, 0 }; for (int i = 0; i < 3; i++) iwl_p32(b + 4 * i, vf[i]); fw_tlv(IWL_TLV_FW_VERSION, b, 12, true); }
    uint8_t cv2[16] = { 0x08, 1, 4, 0,  0x17, 5, 3, 2,  0x01, 0, 99, 6,  0xc8, 1, 1, 5 };
    fw_tlv(IWL_TLV_CMD_VERSIONS, cv2, 16, true);
    fw_sec(0x433000, 4, 1); fw_sec(IWL_SEP_CPU1_CPU2, 0, 0); fw_sec(0x0, 4, 2);
    static iwl_fw_t tf2;
    check(iwl_fw_analisar(fwbin, nfw, &tf2, &e) == 0 && tf2.n_cmdv == 4 && tf2.phy_ver == 4 && tf2.scdq_ver == 3 && tf2.alive_ver == 6 &&
          tf2.mcc_cmd_ver == 1 && tf2.mcc_notif_ver == 5 && tf2.cmdv[3].cmd == 0xc8, "CMD_VERSIONS en el analizador: 4 entradas y los campos sueltos de siempre");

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
        /* Las versiones de la fase C que anuncia (las mismas que se leyeron a mano en D516) y que el driver las sabe todas. */
        bool todas = true;
        for (uint32_t o = 0; o < IWL_O_N; o++) {
            iwl_ver_t w = iwl_ordem_ver(&g, o);
            printf("VAL   %-19s %02x:%02x firmware v%u -> v%u %s\n", iwl_ordens[o].nome, iwl_ordens[o].grp, iwl_ordens[o].cmd, w.fw, w.usada,
                   w.sabe ? "sabe" : "NO SABE");
            if (!w.sabe) todas = false;
        }
        check(todas && g.n_cmdv > 150 && !g.n_cmdv_perdidas, k == 0 ? "QuZ-77: el driver sabe todas las versiones de la fase C (tabla entera)" :
              "ty-77: el driver sabe todas las versiones de la fase C (tabla entera)");
        if (k == 0)
            check(iwl_ordem_ver(&g, IWL_O_PHY).fw == 4 && iwl_ordem_ver(&g, IWL_O_RLC).fw == 2 && iwl_ordem_ver(&g, IWL_O_MAC).fw == 5 &&
                  iwl_ordem_ver(&g, IWL_O_BINDING).fw == 2 && iwl_ordem_ver(&g, IWL_O_ADD_STA).fw == 12 && iwl_ordem_ver(&g, IWL_O_REMOVE_STA).fw == 2 &&
                  iwl_ordem_ver(&g, IWL_O_SCDQ).fw == 3 && iwl_ordem_ver(&g, IWL_O_SESSAO).fw == 1 && iwl_ordem_ver(&g, IWL_O_TX).fw == 9 &&
                  iwl_ordem_ver(&g, IWL_O_TLC).fw == 4 && iwl_ordem_ver(&g, IWL_O_SF).fw == 3 && iwl_ordem_ver(&g, IWL_O_MCAST).fw == 1 &&
                  iwl_ordem_ver(&g, IWL_O_PM).fw == 1 && iwl_taxa_formato(&g) == 2 && iwl_fw_capa(&g, IWL_CAPA_UHB) &&
                  iwl_fw_capa(&g, IWL_CAPA_BINDING_CDB) && !iwl_fw_capa(&g, IWL_CAPA_CDB),
                  "QuZ-77: PHY v4, RLC v2, MAC v5, BINDING v2, ADD_STA v12, REMOVE_STA v2, SCD_QUEUE_CONFIG v3, SESSION v1, TX v9 (tasa v2), TLC v4, SF v3, MCAST v1, PM v1; UHB y BINDING_CDB, sin CDB");
    }
}

/* ---------------------------------------------------------- reentrada al recibir (fallo del U7411, 2026-12-04) */

/* Simula lo que pasaba en el portátil: la entrega de una trama contesta en el acto (iwl_enviar), que vuelve a atender la
 * cola RX y encuentra más tramas. Antes se entregaban dentro (anidando sin límite y pisando el búfer de quitar el
 * relleno); ahora se aplazan al nivel de fuera. */
static iwl_repartidor_t rrep;
static uint32_t r_vistos, r_orden_mal, r_dados_mal, r_por_entregar, r_prof_entrega;
static uint8_t r_seq_esperada, r_vista[64];
static iwl_rep_cb_t r_cb;
static iwl_rep_cb_t r_cb_atual(void) { return r_cb; }

static void r_quadro(uint8_t seq, bool pad, uint8_t *buf, uint32_t *n)
{
    memset(buf, 0, 64);
    buf[0] = 0x88; buf[1] = 0x02;          /* datos QoS: cabecera de 26 bytes */
    uint32_t h = iwl_cab80211(buf), o = h;
    if (pad) { buf[o++] = 0xee; buf[o++] = 0xee; }
    for (int i = 0; i < 20; i++) buf[o + i] = (uint8_t)(seq + i);
    *n = o + 20;
}

static void r_atender_anidado(void);

static void r_entrega(const uint8_t *q, uint32_t n, int dbm, uint8_t canal)
{
    (void)dbm; (void)canal;
    if (rrep.prof > r_prof_entrega) r_prof_entrega = rrep.prof;
    uint32_t h = iwl_cab80211(q);
    uint8_t seq = q[h];
    if (n != h + 20) r_dados_mal++;
    /* orden: las de un mismo nivel, en el orden en que llegaron (las aplazadas, detrás de las que el de fuera ya
     * tenía en la cola RX); aquí basta con que cada una llegue una sola vez */
    if (seq >= 64 || r_vista[seq]++) r_orden_mal++;
    r_vistos++;
    uint8_t copia[64];
    memcpy(copia, q, n < 64 ? n : 64);
    if (r_por_entregar) r_atender_anidado();   /* «contesta» y vuelve a atender la cola */
    if (memcmp(copia, q, n < 64 ? n : 64)) r_dados_mal++;   /* lo que se estaba leyendo no puede cambiar */
    for (int i = 0; i < 20; i++) if (q[h + i] != (uint8_t)(seq + i)) r_dados_mal++;
}

static uint8_t r_proxima;
static uint32_t r_por_vez;
static void r_atender_anidado(void)
{
    iwl_rep_entrar(&rrep);
    for (uint32_t k = 0; k < r_por_vez && r_por_entregar; k++, r_por_entregar--) {   /* llegan r_por_vez tramas más cada vez */
        uint8_t b[64];
        uint32_t n;
        r_quadro(r_proxima, (r_proxima & 1) != 0, b, &n);
        r_proxima++;
        iwl_rep_quadro(&rrep, r_cb, b, n, (b[26] == 0xee), 26, -40, 6);
    }
    iwl_rep_sair(&rrep, r_cb_atual);
}

static uint8_t g_log[16];
static uint32_t g_n;
static void g_entrega(const uint8_t *q, uint32_t n, int dbm, uint8_t canal)
{
    (void)n; (void)dbm; (void)canal;
    if (g_n < 16) g_log[g_n] = q[iwl_cab80211(q)];
    g_n++;
}

static void reentrada(void)
{
    memset(&rrep, 0, sizeof rrep);
    r_cb = r_entrega;
    r_proxima = 0; r_seq_esperada = 0; memset(r_vista, 0, sizeof r_vista); r_vistos = r_orden_mal = r_dados_mal = r_prof_entrega = 0;
    r_por_entregar = 40;
    r_por_vez = 3;   /* el de fuera encuentra 3; cada respuesta, 3 más (ráfaga: la cola crece 2 por trama) */
    r_atender_anidado();   /* el nivel de fuera (como iwl_receber -> atender) */
    printf("VAL reentrada vistos %u prof_max %u prof_entrega %u perdidas %u\n", r_vistos, rrep.prof_max, r_prof_entrega, rrep.perdidas);
    check(r_vistos == 40 && rrep.perdidas == 0, "reentrada: las 40 tramas se entregan (las anidadas, aplazadas), ninguna perdida");
    check(r_orden_mal == 0, "reentrada: cada trama una sola vez");
    check(r_dados_mal == 0, "reentrada: sin el relleno y sin pisar la trama que se está entregando");
    check(rrep.prof_max == 2 && r_prof_entrega == 1, "reentrada: como mucho dos niveles y solo el de fuera entrega (antes anidaba sin límite)");
    check(rrep.prof == 0 && rrep.ini == rrep.fim && !rrep.drenando, "reentrada: al salir, nada pendiente");
    /* cola llena: se cuentan las perdidas, no se escribe fuera */
    memset(&rrep, 0, sizeof rrep);
    iwl_rep_entrar(&rrep); iwl_rep_entrar(&rrep);
    uint8_t b[64]; uint32_t n;
    r_quadro(0, false, b, &n);
    for (uint32_t i = 0; i < IWL_PEND_N + 5; i++) iwl_rep_quadro(&rrep, r_cb, b, n, false, 26, -40, 6);
    check(rrep.perdidas == 6, "reentrada: con la cola llena se pierden (y se cuentan) las que no caben");
    uint32_t fim = rrep.fim;
    iwl_rep_quadro(&rrep, 0, b, n, false, 26, -40, 6);
    check(rrep.fim == fim && rrep.perdidas == 6, "reentrada: sin nadie escuchando no se encola");
    check(rrep.sem_ouvinte == 1, "reentrada: la tirada sin nadie escuchando se cuenta");
    /* D612 (745 G3, 2026-12-07): conectada, lo que llega mientras se manda fuera de iwl_receber (el ACK del TCP desde la
     * tarea de la red) se guarda y se entrega, en orden, en el próximo iwl_receber; antes se perdía ~25 % de la bajada. */
    memset(&rrep, 0, sizeof rrep);
    rrep.guardar = true;
    memset(r_vista, 0, sizeof r_vista); r_vistos = r_orden_mal = r_dados_mal = 0; r_por_entregar = 0;
    r_cb = 0;
    iwl_rep_entrar(&rrep);                                   /* g1_enviar -> atender, sin nadie escuchando */
    for (uint8_t sq = 0; sq < 5; sq++) { r_quadro(sq, false, b, &n); iwl_rep_quadro(&rrep, 0, b, n, false, 26, -40, 6); }
    iwl_rep_sair(&rrep, r_cb_atual);
    check(rrep.ini != rrep.fim && r_vistos == 0 && rrep.sem_ouvinte == 0, "guardar: sin oyente, las 5 se quedan en la cola");
    r_cb = g_entrega; g_n = 0;
    iwl_rep_entrar(&rrep);                                   /* iwl_receber: llegan dos más, nuevas */
    for (uint8_t sq = 5; sq < 7; sq++) { r_quadro(sq, false, b, &n); iwl_rep_quadro(&rrep, r_cb, b, n, false, 26, -40, 6); }
    check(g_n == 0, "guardar: las nuevas no adelantan a las guardadas (el CCMP las tiraría por repetidas)");
    iwl_rep_sair(&rrep, r_cb_atual);
    bool en_orden = g_n == 7;
    for (uint32_t i = 0; i < 7 && en_orden; i++) en_orden = g_log[i] == i;
    check(en_orden && rrep.ini == rrep.fim, "guardar: las 7 entregadas una vez, en orden, y la cola vacía");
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
    check(intel == 11, "once IDs Intel iwlwifi en el catalogo (con las dos 7265, D612)");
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
    reentrada();

    printf("%d comprobaciones, %d fallos\n", oks + falhas, falhas);
    if (falhas == 0) printf("TUDO OK\n");
    return falhas ? 1 : 0;
}
