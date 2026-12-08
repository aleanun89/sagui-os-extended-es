// SPDX-License-Identifier: GPL-3.0-only
/* e1000e_anfitriao.c - pruebas en el anfitrión de la lógica del driver e1000e
 * (Intel I219 de los PCH Tiger Lake/Alder Lake y 82574L, D619): modelos,
 * direcciones y páginas del PHY, órdenes del MDIC, salida del ULP, enlace,
 * erratas por velocidad, valores de los registros, vaciado de los anillos,
 * descriptores y MAC. Las compila y ejecuta tests/h617_red_e1000e.py con el
 * MISMO kernel/rede/e1000e_logica.h que usa el kernel. Imprime "ok ..." o
 * "FALHA ..." y, al final, "TUDO OK". */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../kernel/rede/e1000e_logica.h"

static int falhas, oks;

static void confere(bool c, const char *o_que)
{
    if (c) { oks++; printf("ok %s\n", o_que); }
    else { falhas++; printf("FALHA %s\n", o_que); }
}

static void modelos(void)
{
    const e1000e_modelo_t *m = e1000e_modelo(0x8086, 0x15FB);
    confere(m && m->familia == E1E_FAM_PCH_TGP && strstr(m->nome, "I219-LM"), "8086:15fb es la I219-LM de Tiger Lake");
    m = e1000e_modelo(0x8086, 0x10D3);
    confere(m && m->familia == E1E_FAM_82574 && !e1000e_es_pch(m->familia), "8086:10d3 es la 82574L (sin PCH)");
    confere(e1000e_modelo(0x8086, 0x1A1E) && e1000e_es_pch(e1000e_modelo(0x8086, 0x1A1E)->familia), "8086:1a1e (Alder Lake) es PCH");
    confere(e1000e_modelo(0x8086, 0x100E) == 0, "8086:100e (82540EM) es del e1000, no de este");
    confere(e1000e_modelo(0x8086, 0x156F) == 0, "8086:156f (I219 de SPT, errata propia) no se reclama");
    confere(e1000e_modelo(0x8086, 0x15BD) == 0, "8086:15bd (CNP) no se reclama todavía");
    confere(e1000e_modelo(0x8086, 0x550A) == 0, "8086:550a (MTP: K1 distinto) no se reclama");
    confere(e1000e_modelo(0x8086, 0x153A) == 0, "8086:153a (I217) no se reclama");
    confere(e1000e_modelo(0x10EC, 0x15FB) == 0, "otro fabricante con el mismo modelo: no");
    confere(!e1000e_confirmado(0x15FB) && !e1000e_confirmado(0x10D3), "ningún modelo confirmado aún: todos experimentales");
    int dup = 0;
    int n = (int)(sizeof e1000e_modelos / sizeof e1000e_modelos[0]);
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++) if (e1000e_modelos[i].modelo == e1000e_modelos[j].modelo) dup++;
    confere(dup == 0, "sin identificadores repetidos");
}

static void phy(void)
{
    confere(e1000e_phy_dir(E1E_FAM_PCH_TGP, E1E_MII_BMCR) == 2, "PCH: registros MII en la dirección 2");
    confere(e1000e_phy_dir(E1E_FAM_PCH_TGP, E1E_CV_SMB_CTRL) == 1, "PCH: página 769 (CV_SMB_CTRL) en la dirección 1");
    confere(e1000e_phy_dir(E1E_FAM_PCH_TGP, E1E_PHY_REG(767, 20)) == 2, "PCH: página 767 en la 2");
    confere(e1000e_phy_dir(E1E_FAM_PCH_TGP, E1E_ULP_CONFIG1) == 1, "PCH: página 779 (ULP_CONFIG1) en la 1");
    confere(e1000e_phy_dir(E1E_FAM_82574, E1E_MII_BMCR) == 1, "82574: el PHY en la dirección 1");
    confere(E1E_CV_SMB_CTRL == (769u * 32 + 23), "CV_SMB_CTRL = página 769, registro 23");
    confere(E1E_PHY_PAGINA(E1E_HV_PM_CTRL) == 770 && E1E_PHY_NUM(E1E_HV_PM_CTRL) == 17, "HV_PM_CTRL = 770/17");
    confere(!e1000e_phy_precisa_pagina(E1E_FAM_PCH_TGP, E1E_MII_PHYID1), "registros 0-15: sin página");
    confere(e1000e_phy_precisa_pagina(E1E_FAM_PCH_TGP, E1E_EMI_ADDR), "registro 16 de la página 0: con página (0)");
    confere(e1000e_phy_valor_pagina(E1E_EMI_ADDR) == 0, "la página 0 se escribe como 0");
    confere(e1000e_phy_precisa_pagina(E1E_FAM_PCH_TGP, E1E_ULP_CONFIG1) && e1000e_phy_valor_pagina(E1E_ULP_CONFIG1) == (779 << 5),
            "ULP_CONFIG1: página 779 desplazada 5 bits");
    confere(e1000e_phy_valor_pagina(E1E_PHY_REG(768, 25)) == 0, "la página 768 se escribe como 0");
    confere(e1000e_phy_dir_pagina(E1E_FAM_PCH_TGP) == 1 && e1000e_phy_dir(E1E_FAM_PCH_TGP, E1E_EMI_ADDR) == 2,
            "PCH: la página se elige en la dirección 1 aunque el registro (EMI, página 0) esté en la 2");
    confere(!e1000e_phy_precisa_pagina(E1E_FAM_82574, 17), "82574: nunca página");

    uint32_t c = e1000e_mdic_ler(2, 3);
    confere(c == (3u << 16 | 2u << 21 | 0x08000000u), "MDIC: lectura del registro 3, PHY 2");
    c = e1000e_mdic_escrever(1, 0x1F, 0x6160);
    confere(c == (0x6160u | 0x1Fu << 16 | 1u << 21 | 0x04000000u), "MDIC: escritura de la página");
    confere(e1000e_mdic_ok(E1E_MDIC_READY | 3u << 16 | 0x0154, 3), "MDIC listo con el registro pedido");
    confere(!e1000e_mdic_ok(3u << 16, 3), "MDIC sin READY: no");
    confere(!e1000e_mdic_ok(E1E_MDIC_READY | E1E_MDIC_ERROR | 3u << 16, 3), "MDIC con ERROR: no");
    confere(!e1000e_mdic_ok(E1E_MDIC_READY | 2u << 16, 3), "MDIC contestó otro registro: no");

    confere(e1000e_phy_id_valido(0x0154, 0x00A0) && e1000e_phy_i219(0x0154, 0x00A0), "PHY 0154:00a0 es el de las I219");
    confere(e1000e_phy_i219(0x0154, 0x00A4) && !e1000e_phy_i219(0x0141, 0x0CB0), "revisiones 00ax sí; un Marvell no");
    confere(!e1000e_phy_id_valido(0xFFFF, 0xFFFF) && !e1000e_phy_id_valido(0, 0), "todo unos o todo ceros: no contesta");

    uint16_t u = e1000e_ulp_config1_limpo(0xFFFF);
    confere(u == (uint16_t)(0xFFFF & ~0x1D74u), "ULP_CONFIG1 sin los bits de ULP (0x1d74)");
    confere((e1000e_ulp_config1_limpo(0x1D75) | E1E_ULP_CONFIG1_START) == 0x0001, "ULP_CONFIG1: solo START al aplicar");
    confere(e1000e_anar() == 0x01E1, "ANAR: 10/100 half y full, sin pausa");
    confere(e1000e_gtcr(0x0000) == 0x0300 && e1000e_gtcr(0x1C00) == 0x1F00, "GTCR: 1000 full y half, resto intacto");
}

static void enlace(void)
{
    e1000e_enlace_t e = e1000e_enlace_de_status(0x00080080u);
    confere(!e.enlace && e.velocidade == 0, "sin LU: sin enlace");
    e = e1000e_enlace_de_status(E1E_STATUS_LU | E1E_STATUS_FD | 0x80u);
    confere(e.enlace && e.completo && e.velocidade == 1000, "LU + FD + velocidad 10b: 1000 full");
    e = e1000e_enlace_de_status(E1E_STATUS_LU | 0x40u);
    confere(e.enlace && !e.completo && e.velocidade == 100, "velocidad 01: 100 half");
    e = e1000e_enlace_de_status(E1E_STATUS_LU | E1E_STATUS_FD | 0xC0u);
    confere(e.velocidade == 1000, "velocidad 11: 1000");

    confere(e1000e_tipg_base() == 0x00602008u, "TIPG de cobre 8/8/6");
    bool emi = false;
    e1000e_enlace_t e10h = { true, false, 10 }, e100f = { true, true, 100 }, e1000f = { true, true, 1000 };
    uint32_t t = e1000e_tipg_enlace(0x00602008u, e10h, &emi);
    confere(t == 0x006020FFu && !emi, "10 half: IPGT 0xFF y EMI a 0");
    t = e1000e_tipg_enlace(0x00602008u, e100f, &emi);
    confere(t == 0x0060200Cu && emi, "100 full: IPGT 0xC y EMI a 1");
    t = e1000e_tipg_enlace(0x006020FFu, e1000f, &emi);
    confere(t == 0x00602008u && emi, "1000 full: IPGT 8");

    confere(e1000e_pll_clock_gate(0xF800, 1000) == 0xF8FA, "PLL a 1000: 0xFA, bits altos intactos");
    confere(e1000e_pll_clock_gate(0xFFFF, 100) == (0xF800 | 0x3E8), "PLL a 100: 0x3E8");
    uint16_t n;
    confere(e1000e_reg776_20(0x1234, 100, &n) && n == 0xC023, "776/20 a 100: 0xC023");
    confere(!e1000e_reg776_20(0x18u << 2, 1000, &n) && n == (0x18u << 2), "776/20 a 1000 con hueco 0x18: nada");
    confere(e1000e_reg776_20(0xC003 | (0x10u << 2), 1000, &n) && n == (0xC003 | (0x18u << 2)), "776/20 a 1000 con hueco 0x10: sube a 0x18");
    confere(e1000e_fextnvm4_beacon(0xABCD0000u) == 0xABCD0007u, "FEXTNVM4: baliza de 8 us");
}

static void registros(void)
{
    confere(e1000e_rctl() == 0x04008002u, "RCTL: EN, BAM, SECRC, búfer 2048");
    confere(e1000e_tctl() == (0x0000000Au | 0x01000000u | 0xF0u | 0x3F000u), "TCTL: EN, PSP, RTLC, CT 15, COLD 63");
    confere(e1000e_txdctl(0x003F003Fu) == (0x0100001Fu | 0x01010000u | 0x00400000u), "TXDCTL: WTHRESH 1, PTHRESH 31, bit 22");
    confere(e1000e_tarc0_pch(0) == 0x0D800000u, "TARC0 de las PCH: bits 23, 24, 26, 27");
    confere(e1000e_tarc1_pch(0, 0) == 0x55000000u, "TARC1 sin MULR: 24, 26, 28, 30");
    confere(e1000e_tarc1_pch(1u << 28, E1E_TCTL_MULR) == 0x45000000u, "TARC1 con MULR: sin el 28");
    confere(e1000e_tarc0_82574(0) == 0x04000000u, "TARC0 de la 82574: errata del bit 26");
    confere(e1000e_precisa_vaciar(0x0100, 512), "0xE4 con FLUSH_DESC_REQUIRED y TDLEN: vaciar");
    confere(!e1000e_precisa_vaciar(0x0100, 0), "sin anillo de envío (TDLEN 0): no");
    confere(!e1000e_precisa_vaciar(0x00FF, 512), "sin el bit 8: no");
    /* Registros que no deben moverse (comparados con la documentación de Intel). */
    confere(E1E_FWSM == 0x5B54 && E1E_H2ME == 0x5B50 && E1E_EXTCNF_CTRL == 0x0F00, "FWSM, H2ME, EXTCNF_CTRL");
    confere(E1E_FEXTNVM7 == 0xE4 && E1E_FEXTNVM11 == 0x5BBC && E1E_FEXTNVM3 == 0x3C, "FEXTNVM3/7/11");
    confere(E1E_FFLT_DBG == 0x5F04 && E1E_KABGTXD == 0x3004 && E1E_PBECCSTS == 0x100C, "FFLT_DBG, KABGTXD, PBECCSTS");
    confere(E1E_TARC0 == 0x3840 && E1E_TARC1 == 0x3940 && E1E_TXDCTL1 == 0x3928, "TARC0/1, TXDCTL1");
    confere(E1E_FWSM_FW_VALID == 0x8000 && E1E_FWSM_ULP_CFG_DONE == 0x400 && E1E_FWSM_RSPCIPHY == 0x40, "bits de FWSM");
    confere(E1E_CTRL_EXT_FORCE_SMBUS == 0x800 && E1E_CTRL_EXT_LPCD == 0x4, "bits de CTRL_EXT (SMBus, LPCD)");
}

static void descriptores(void)
{
    uint8_t d[16];
    memset(d, 0xAA, sizeof d);
    e1000e_txd(d, 0x12345678u, 1514, E1E_TXD_CMD_EOP | E1E_TXD_CMD_IFCS | E1E_TXD_CMD_RS);
    confere(d[0] == 0x78 && d[3] == 0x12 && d[4] == 0 && d[7] == 0, "TX: dirección de 64 bits, alta a 0");
    confere(d[8] == (1514 & 0xFF) && d[9] == (1514 >> 8) && d[11] == 0x0B && d[12] == 0, "TX: longitud, EOP|IFCS|RS, estado 0");
    uint8_t r[16] = { 0 };
    confere(e1000e_rxd(r, 1514) == 0, "RX sin DD: nada");
    r[8] = 60; r[12] = E1E_RXD_STA_DD | E1E_RXD_STA_EOP;
    confere(e1000e_rxd(r, 1514) == 60, "RX con DD y EOP: 60 bytes");
    r[13] = 0x01;
    confere(e1000e_rxd(r, 1514) == -1, "RX con error: descartada");
    r[13] = 0; r[12] = E1E_RXD_STA_DD;
    confere(e1000e_rxd(r, 1514) == -1, "RX sin EOP (partida): descartada");
    r[12] = E1E_RXD_STA_DD | E1E_RXD_STA_EOP; r[8] = 0xF0; r[9] = 0x05;
    confere(e1000e_rxd(r, 1514) == -1, "RX de 1520 bytes: descartada");
}

static void mac(void)
{
    uint8_t m[6], z[6] = { 0 }, f[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }, mc[6] = { 0x01, 0, 0x5E, 0, 0, 1 };
    e1000e_mac_de_regs(0x563412A0u, 0x80009A78u, m);
    confere(m[0] == 0xA0 && m[1] == 0x12 && m[3] == 0x56 && m[4] == 0x78 && m[5] == 0x9A, "MAC desde RAL/RAH");
    uint32_t ral, rah;
    e1000e_mac_para_regs(m, &ral, &rah);
    confere(ral == 0x563412A0u && rah == 0x80009A78u, "MAC a RAL/RAH con AV");
    confere(e1000e_mac_valida(m), "MAC unicast válida");
    confere(!e1000e_mac_valida(z) && !e1000e_mac_valida(f) && !e1000e_mac_valida(mc), "ceros, unos y multicast: no");
}

int main(void)
{
    modelos();
    phy();
    enlace();
    registros();
    descriptores();
    mac();
    printf("%d comprobaciones, %d fallos\n", oks + falhas, falhas);
    if (falhas) return 1;
    printf("TUDO OK\n");
    return 0;
}
