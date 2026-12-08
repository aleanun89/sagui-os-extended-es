// SPDX-License-Identifier: GPL-3.0-only
/* bge_anfitriao.c - pruebas en el anfitrión de la lógica del driver bge
 * (Broadcom BCM5762, D611): modelo, identificador del chip, MAC, cerrojos del
 * APE, descriptores, anillos, bloque de estado, valores de los registros y
 * resolución del enlace del PHY. Las compila y ejecuta tests/h608_red_bge.py
 * con el MISMO kernel/rede/bge_logica.h que usa el kernel. Imprime "ok ..." o
 * "FALHA ..." y, al final, "TUDO OK". */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../kernel/rede/bge_logica.h"

static int falhas, oks;

static void confere(bool c, const char *o_que)
{
    if (c) { oks++; printf("ok %s\n", o_que); }
    else { falhas++; printf("FALHA %s\n", o_que); }
}

static void modelos(void)
{
    const bge_modelo_t *m = bge_modelo(0x14E4, 0x1687);
    confere(m && strcmp(m->nome, "Broadcom BCM5762 NetXtreme Gigabit") == 0, "14e4:1687 es la BCM5762");
    confere(bge_modelo(0x14E4, 0x1665) == 0, "14e4:1665 (BCM5717) no se reclama");
    confere(bge_modelo(0x14E4, 0x16B0) == 0, "14e4:16b0 (BCM57765) no se reclama");
    confere(bge_modelo(0x14E4, 0x1690) == 0, "14e4:1690 (BCM57760) no se reclama");
    confere(bge_modelo(0x8086, 0x1687) == 0, "otro fabricante con el mismo modelo: no");
    confere(bge_modelo(0x10EC, 0x8168) == 0, "una Realtek: no");
}

static void chip(void)
{
    /* La 5762 pone 0x0F en el ASIC de MISC_HOST_CTRL y el de verdad en 0xF4. */
    uint32_t id = bge_chip_id(0xF0000000u | 0x00000098u, 0x05762000u);
    confere(id == 0x05762000u, "ASIC 0x0F: se usa el registro de producto");
    confere(bge_asic(id) == BGE_ASIC_5762, "ASIC 5762");
    id = bge_chip_id(0x57650000u, 0x05762000u);
    confere(id == 0x5765 && bge_asic(id) == 0x5, "ASIC distinto de 0x0F: el de MISC_HOST_CTRL (no es 5762)");
    confere(bge_asic(bge_chip_id(0xF0000000u, 0x05717000u)) == 0x5717, "5717 por el registro de producto: no es 5762");
    char s[4];
    bge_rev_texto(0x05762000u, s);
    confere(strcmp(s, "A0") == 0, "05762000 = A0");
    bge_rev_texto(0x05762101u, s);
    confere(strcmp(s, "B1") == 0, "05762101 = B1");
    bge_rev_texto(0x0576200Cu, s);
    confere(strcmp(s, "A12") == 0, "metal 12 = A12");
}

static void mac(void)
{
    uint8_t m[6], esperada[6] = { 0x3C, 0xA8, 0x2A, 0x01, 0x02, 0x03 };
    memset(m, 0, 6);
    confere(bge_mac_de_sram(0x484B3CA8u, 0x2A010203u, m) && memcmp(m, esperada, 6) == 0,
            "MAC del buzón de la SRAM con la firma HK");
    memset(m, 0, 6);
    confere(!bge_mac_de_sram(0x00003CA8u, 0x2A010203u, m) && m[0] == 0, "sin la firma HK: no hay MAC (y no se toca)");
    bge_mac_de_regs(0x00003CA8u, 0x2A010203u, m);
    confere(memcmp(m, esperada, 6) == 0, "MAC de MAC_ADDR_0");
    uint32_t hi, lo;
    bge_mac_para_regs(esperada, &hi, &lo);
    confere(hi == 0x3CA8u && lo == 0x2A010203u, "MAC a MAC_ADDR_0 (ida y vuelta)");
    confere(bge_semilla_backoff(esperada) == ((0x3C + 0xA8 + 0x2A + 1 + 2 + 3) & 0x3FF), "semilla del retroceso = suma");
    uint8_t ff[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }, cero[6] = { 0 }, multi[6] = { 0x01, 0, 0x5E, 0, 0, 1 };
    uint8_t inventada[6] = { 0x02, 0x53, 0x47, 0x00, 0x01, 0x00 };
    confere(bge_mac_valida(esperada) && bge_mac_valida(inventada), "MAC normales válidas (también la local inventada)");
    confere(!bge_mac_valida(ff) && !bge_mac_valida(cero) && !bge_mac_valida(multi), "todo unos, todo ceros o de grupo: no");
}

static void ape(void)
{
    confere(bge_ape_bit(0, BGE_APE_LOCK_GRC) == BGE_APE_LOCK_DRIVER, "función 0, GRC: bit del driver (0x1000)");
    confere(bge_ape_bit(1, BGE_APE_LOCK_GRC) == 0x2, "función 1, GRC: 1 << 1");
    confere(bge_ape_bit(1, BGE_APE_LOCK_MEM) == 0x2, "función 1, MEM: 1 << 1");
    confere(bge_ape_bit(2, BGE_APE_LOCK_PHY0) == BGE_APE_LOCK_DRIVER, "cerrojos del PHY: siempre el bit del driver");
    confere(bge_ape_bit(3, bge_ape_cerrojo_phy(3)) == BGE_APE_LOCK_DRIVER, "PHY3: bit del driver");
    confere(bge_ape_cerrojo_phy(0) == 0 && bge_ape_cerrojo_phy(1) == 2 && bge_ape_cerrojo_phy(2) == 3 &&
            bge_ape_cerrojo_phy(3) == 5, "cerrojos de PHY por función: 0, 2, 3, 5");
    confere(BGE_APE_LOCK_REQ == 0x8400 && BGE_APE_LOCK_GRANT == 0x8420, "registros de petición y concesión del APE");
}

static void anillos(void)
{
    confere(bge_rcb_std() == (512u << 16 | 1536u << 2), "RCB estándar: 512 entradas, búfer de 1536");
    confere(bge_rcb_tx() == 512u << 16, "RCB de envío: 512 entradas");
    confere(bge_rcb_ret() == 1024u << 16, "RCB de retorno: 1024 entradas");
    confere(bge_avanzar(511, 1, BGE_TX_ANEL) == 0 && bge_avanzar(1023, 2, BGE_RET_ANEL) == 1, "avanzar da la vuelta");
    confere(bge_ocupados(3, 510, BGE_TX_ANEL) == 5 && bge_ocupados(7, 7, BGE_TX_ANEL) == 0, "ocupados con la vuelta");
    confere(bge_umbral_std(128) == 16 && bge_umbral_std(4) == 1 && bge_umbral_std(2048) == 64, "umbral de reposición");

    uint32_t d[8];
    memset(d, 0xAA, sizeof d);
    bge_rxd_montar(d, 0x01234000u, 77);
    confere(d[0] == 0 && d[1] == 0x01234000u, "RX: dirección de 64 bits, la alta a 0");
    confere(d[2] == (77u << 16 | 1536u) && d[3] == BGE_RXD_FLAG_END, "RX: índice, longitud y END");
    confere(d[4] == 0 && d[5] == 0 && d[6] == 0 && d[7] == (0x10000u | 77), "RX: opaco = anillo estándar | índice");

    /* Lo que devuelve la tarjeta en el anillo de retorno: el mismo descriptor
     * con la longitud recibida (con el CRC) y los errores. */
    uint32_t r[8];
    memcpy(r, d, sizeof r);
    r[2] = 77u << 16 | (60 + 4);
    bge_rx_info_t i = bge_ret_decodificar(r, 128, 1514);
    confere(i.estado == BGE_RX_BIEN && i.indice == 77 && i.n == 60, "retorno: trama de 60 bytes sin el CRC");
    r[2] = 77u << 16 | (1514 + 4);
    i = bge_ret_decodificar(r, 128, 1514);
    confere(i.estado == BGE_RX_BIEN && i.n == 1514, "retorno: trama máxima");
    r[2] = 77u << 16 | (1515 + 4);
    confere(bge_ret_decodificar(r, 128, 1514).estado == BGE_RX_TAMANO, "retorno: trama demasiado larga");
    r[2] = 77u << 16 | 10;
    confere(bge_ret_decodificar(r, 128, 1514).estado == BGE_RX_TAMANO, "retorno: trama más corta que una cabecera");
    r[2] = 77u << 16 | 64;
    r[5] = BGE_RXD_ERR_CRC;
    i = bge_ret_decodificar(r, 128, 1514);
    confere(i.estado == BGE_RX_ERROR && i.erros == BGE_RXD_ERR_CRC, "retorno: error de CRC");
    r[5] = BGE_RXD_ERR_NIBBLE | 0x1234;
    confere(bge_ret_decodificar(r, 128, 1514).estado == BGE_RX_BIEN, "retorno: «odd nibble» solo no es error (y la VLAN no cuenta)");
    r[5] = BGE_RXD_ERR_NIBBLE | BGE_RXD_ERR_CORTA;
    confere(bge_ret_decodificar(r, 128, 1514).estado == BGE_RX_ERROR, "retorno: «odd nibble» con otro error: descartada");
    r[5] = BGE_RXD_ERR_NIBBLE | BGE_RXD_ERR_CRC;
    confere(bge_ret_decodificar(r, 128, 1514).estado == BGE_RX_ERROR, "retorno: «odd nibble» con CRC malo: descartada");
    r[5] = 0;
    r[7] = 0x20000u | 77;
    confere(bge_ret_decodificar(r, 128, 1514).estado == BGE_RX_OTRO_ANEL, "retorno: opaco del anillo jumbo: rechazado");
    r[7] = 0x10000u | 200;
    confere(bge_ret_decodificar(r, 128, 1514).estado == BGE_RX_INDICE, "retorno: búfer fuera de rango");
    r[7] = 0x10000u | 127;
    confere(bge_ret_decodificar(r, 128, 1514).estado == BGE_RX_BIEN, "retorno: último búfer válido");

    uint32_t t[4];
    memset(t, 0xAA, sizeof t);
    bge_txd_montar(t, 0x00500000u, 60);
    confere(t[0] == 0 && t[1] == 0x00500000u && t[2] == (60u << 16 | BGE_TXD_FLAG_END) && t[3] == 0,
            "TX: dirección, longitud << 16 | END, sin VLAN");

    confere(bge_sb_ret_prod(0x00070005u) == 5 && bge_sb_tx_cons(0x00070005u) == 7, "bloque de estado: palabra 4");
    confere(bge_sb_std_cons(0x00090000u) == 9, "bloque de estado: palabra 2");
}

static void registros(void)
{
    confere(bge_misc_host_ctrl(true) == (0x02 | 0x08 | 0x80 | 0x10), "MISC_HOST_CTRL con la interrupción enmascarada");
    confere(!(bge_misc_host_ctrl(false) & BGE_MHC_MASK_PCI_INT) && !(bge_misc_host_ctrl(true) & BGE_MHC_CLEAR_INT),
            "MISC_HOST_CTRL sin máscara; nunca CLEAR_INT");
    confere(bge_pcistate(false) == 0x60 && bge_pcistate(true) == (0x60 | 0x70000u), "PCISTATE con y sin APE");
    confere(bge_dma_rw_ctrl(0x00000000u) == 0x76000001u, "DMA_RW_CTRL 57765+: 7/6 y sin alinear a la caché");
    confere(bge_dma_rw_ctrl(0x00000F00u) == 0x76000F01u, "DMA_RW_CTRL conserva lo del arranque");

    uint32_t g = bge_grc_mode(0xFFFFFFFFu, false);
    confere((g & 0x34) == 0x34 && (g & BGE_GRCMODE_IRQ_FLOW_ATTN), "GRC_MODE: intercambios de little-endian y FLOW_ATTN");
    confere((g & 0x000480C0u) == 0x000480C0u, "GRC_MODE: conserva los bits del canal del APE");
    confere(!(g & BGE_GRCMODE_HOST_SENDBDS), "GRC_MODE tras el reinicio: aún sin la pila del PC");
    g = bge_grc_mode(0, true);
    confere((g & 0x000480C0u) == 0, "GRC_MODE: no inventa los bits del APE");
    confere((g & BGE_GRCMODE_HOST_SENDBDS) && (g & BGE_GRCMODE_HOST_STACKUP) && (g & BGE_GRCMODE_NO_TX_PHDR) &&
            (g & BGE_GRCMODE_IRQ_MAC_ATTN), "GRC_MODE final: envío en el PC, pila en marcha");
    confere(bge_misc_cfg_prescaler(0x200000FFu) == (0x20000000u | 130u), "prescaler 65 << 1");
    uint32_t rs = bge_rdma_rsrvctrl(0xFFFFFFFFu);
    confere((rs & 0xFFE00000u) == 0x28000000u && (rs & 0xFF0u) == 0xC00u && (rs & 0xFF000u) == 0xC0000u &&
            (rs & BGE_RSRV_FIFO_OFLW_FIX), "RDMA_RSRVCTRL de la 5762");
    confere((rs & 0x3u) == 0x3u, "RDMA_RSRVCTRL conserva los bits bajos");
    confere((bge_rdmac_mode(0) & 0x3FEu) == 0x3FEu && !(bge_rdmac_mode(0) & BGE_RDMAC_H2BNC_VLAN) &&
            (bge_rdmac_mode(BGE_RDMAC_H2BNC_VLAN) & BGE_RDMAC_H2BNC_VLAN), "RDMAC_MODE: conserva solo el bit del APE");
    confere((bge_rdmac_mode(0) & 1u) == 0, "RDMAC_MODE: sin el bit de reinicio");
    confere(bge_tx_lengths(0, false) == 0x2620u && bge_tx_lengths(0, true) == 0x26FFu, "TX_LENGTHS 6/2/32 y 0xFF");
    confere(bge_tx_lengths(0xFFFFFFFFu, false) == (0xFFFF0000u | 0x2620u), "TX_LENGTHS conserva jumbo/cuenta atrás");
    confere(bge_tx_mode(0xFFFFFFFFu) == (0x2u | 0x100u | 0x00C00000u), "TX_MODE: enable, MBUF_FIX y lo de la 5762");
    confere(bge_rx_mode() == (0x2u | 0x01000000u | 0x02000000u), "RX_MODE con IPV4_FRAG_FIX");
    confere(bge_devctl(0x5810) == 0x4000 && bge_devctl(0x2000) == 0x2000 && bge_devctl(0x4000) == 0x4000,
            "DevCtl: MRRS como mucho 2048, sin RO ni NS");
}

static void phy(void)
{
    confere(bge_anar() == 0x01E1, "ANAR 10/100 en los dos dúplex");
    confere(bge_gtcr(0x0000) == 0x0300 && bge_gtcr(0x1C00) == 0x1F00, "GTCR 1000 full y half, conserva el resto");
    confere(bge_phy_5762(0x600D, 0x8786) && !bge_phy_5762(0x0020, 0x60C0) && !bge_phy_5762(0x600D, 0x84A0),
            "identificador del PHY de la 5762");

    bge_enlace_t e = bge_phy_resolver(0x7949, 0x0700, 0x01E1, 0, 0x0300, 0);
    confere(!e.enlace, "sin el bit de enlace en BMSR: abajo");
    e = bge_phy_resolver(0x796D, 0x0700 | 0x0004, 0x01E1, 0xC5E1, 0x0300, 0x3C00);
    confere(e.enlace && e.velocidade == 1000 && e.completo && e.de_aux, "AUX 7: 1000 full");
    e = bge_phy_resolver(0x796D, 0x0500, 0x01E1, 0xC5E1, 0x0300, 0);
    confere(e.enlace && e.velocidade == 100 && e.completo, "AUX 5: 100 full");
    e = bge_phy_resolver(0x796D, 0x0300, 0x01E1, 0, 0x0300, 0);
    confere(e.enlace && e.velocidade == 100 && !e.completo, "AUX 3: 100 half");
    e = bge_phy_resolver(0x796D, 0x0200, 0x01E1, 0, 0x0300, 0);
    confere(e.enlace && e.velocidade == 10 && e.completo, "AUX 2: 10 full");
    e = bge_phy_resolver(0x796D, 0x0600, 0x01E1, 0, 0x0300, 0);
    confere(e.enlace && e.velocidade == 1000 && !e.completo, "AUX 6: 1000 half");
    e = bge_phy_resolver(0x796D, 0x0000, 0x01E1, 0x45E1, 0x0300, 0x0800);
    confere(e.enlace && e.velocidade == 1000 && e.completo && !e.de_aux, "AUX sin resolver: 1000 full por lo anunciado");
    e = bge_phy_resolver(0x796D, 0xFFFF, 0x01E1, 0x0081, 0x0300, 0);
    confere(e.enlace && e.velocidade == 100 && !e.completo && !e.de_aux, "AUX ilegible: 100 half por lo anunciado");
    e = bge_phy_resolver(0x796D, 0x0000, 0x01E1, 0x0001, 0x0300, 0);
    confere(!e.enlace, "nada en común: sin resolver = sin enlace (se mira en la próxima vuelta)");

    bge_enlace_t g = { true, 1000, true, true }, h = { true, 100, false, true }, n = { false, 0, false, false };
    uint32_t base = 0x08000000u | 0x10000000u | 0x00E00000u | 0x0Eu;
    uint32_t v = bge_mac_mode_enlace(base, g);
    confere((v & 0x0Cu) == 0x08 && !(v & 0x02) && (v & 0x18E00000u) == 0x18E00000u, "MAC_MODE 1000 full: GMII y conserva APE/motores");
    v = bge_mac_mode_enlace(base, h);
    confere((v & 0x0Cu) == 0x04 && (v & 0x02), "MAC_MODE 100 half: MII y half-duplex");
    v = bge_mac_mode_enlace(base, n);
    confere((v & 0x0Cu) == 0x04 && !(v & 0x02), "MAC_MODE sin enlace: MII, sin half-duplex");
}

int main(void)
{
    modelos();
    chip();
    mac();
    ape();
    anillos();
    registros();
    phy();
    printf("%d ok, %d fallos\n", oks, falhas);
    if (falhas) return 1;
    printf("TUDO OK\n");
    return 0;
}
