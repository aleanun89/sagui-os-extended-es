// SPDX-License-Identifier: GPL-3.0-only
/* e1000e.c - driver de las Ethernet Intel I219 de los PCH de Tiger Lake y
 * Alder Lake (la 8086:15fb, I219-LM, del Fujitsu LIFEBOOK U7411) y de la
 * 82574L (8086:10d3, la «e1000e» que emula el QEMU), D619.
 *
 * EXPERIMENTAL: ningún modelo está probado todavía en hardware real. El
 * arranque solo DETECTA la tarjeta (leyendo, sin escribir nada) y deja en el
 * klog el estado en que la dejó la BIOS ([E1000E]); se enciende con
 * «ifconfig eth0 experimental», como el r8169, el alc y el bge (D091, D200, D611).
 *
 * Código propio (D619). Registros, bits y orden de los pasos: documentación de
 * Intel y el código compartido de Intel que usa em(4) de FreeBSD
 * (sys/dev/e1000, BSD-3-Clause), consultado como referencia (valores y
 * secuencias, no código; docs/terceros.md). Nada del e1000e de Linux
 * (GPL v2 sin «o posterior»). La lógica pura está en e1000e_logica.h, probada en el
 * anfitrión (h617).
 *
 * Lo delicado del I219 (el MAC está en el PCH; el PHY, fuera, unido por
 * PCIe/SMBus), en el orden en que se hace al encenderlo:
 *   1. el PHY puede estar en ULP (consumo ultra bajo) o hablando por SMBus
 *      (lo deja así el firmware UEFI o el ME): se le saca de ahí con el ME si
 *      hay firmware (H2ME/FWSM) o a mano (CV_SMB_CTRL, ULP_CONFIG1), forzando
 *      el MAC a SMBus y conmutando LANPHYPC si el PHY no contesta por MDIO;
 *   2. todo acceso al PHY y el reinicio van con el semáforo con el ME
 *      (EXTCNF_CTRL.SWFLAG), y el reinicio del PHY solo si el ME lo permite
 *      (FWSM.RSPCIPHY);
 *   3. antes del reinicio del MAC, si la tarjeta avisa de descriptores a
 *      medias (espacio de configuración 0xE4), se vacían los anillos en
 *      anillos NUESTROS (nunca se escribe en la memoria que dejó la UEFI);
 *   4. reinicio conjunto de MAC y PHY con sus esperas (LAN_INIT_DONE);
 *   5. la MAC: la de RAL/RAH (la carga el hardware desde la NVM, que en el
 *      I219 está en la flash SPI del PCH); si el reinicio no la deja, la que
 *      había antes (la de la BIOS). La flash SPI solo se LEE (2026-12-20,
 *      autorizado por el mantenedor), para la configuración del PHY que pide la
 *      NVM; nunca se escribe ni se borra;
 *   6. las erratas que dependen de la velocidad (TIPG, EMI, reloj del PLL,
 *      registro 776/20) se aplican al subir el enlace.
 * Sin ME/AMT, sin WoL, sin EEE, sin interrupciones (el I219 del Fujitsu no
 * tiene línea INTx: IRQ 255): la tarea de la red consulta el anillo a cada tic,
 * como el bge. Esperas medidas con el TSC y todas con límite; DMA por debajo
 * de 4 GB (D008). */
#include "rede.h"
#include "console.h"
#include "cpu.h"
#include "info_hardware.h"
#include "memoria.h"
#include "paginacao.h"
#include "portas.h"
#include "relogio.h"
#include "texto.h"
#include "e1000e_logica.h"

/* 256 descriptores de RX (una página): a 1000 Mb/s, con la tarea de la red vaciando el anillo a cada tic (10 ms), 64 se
 * llenaban en menos de 1 ms de ráfaga y se perdían tramas (U7411, 2026-12-20: subida a la máquina a 0,4 MB/s). */
#define N_RX   256                /* RDLEN múltiplo de 128 bytes */
#define N_TX   32
#define BUF    2048

static volatile uint8_t *regs;
static uint32_t bar_fis;
static pci_disp_t pci_e1e;
static const e1000e_modelo_t *mod;
static uint8_t fam, revisao, cap_pm;
static bool ligada, pch;

static uint8_t *rx, *tx, *rx_buf, *tx_buf;
static uint32_t rx_prox, tx_prox;

static e1000e_enlace_t enlace;
static uint32_t proximo_sondeo;
static uint32_t tdh_visto, tx_parado_desde;
static bool avisou_parado;

static uint16_t phy_id1, phy_id2;
static uint8_t mac_bios[6], mac_atual[6];
static const char *origem_mac = "-";
static int swflag_nosso;          /* profundidad: el semáforo es nuestro si > 0 */

/* Lo que dejó la BIOS (leído al detectar, antes de escribir nada) y lo que pasó al encender. */
static struct {
    bool lido;
    uint32_t ctrl, status, ctrl_ext, fwsm, extcnf, h2me, rctl, tctl, tdlen, rdlen, fextnvm7, anel, comando;
} bios;
static struct {
    uint32_t ms_ulp, ms_lanphypc, ms_lan_init, ms_mestre;
    const char *ulp, *phy;
    bool vaciado, forzou_smbus, lanphypc, phy_reiniciado, lcd_por_software;
    uint16_t oem_antes, oem_depois;   /* bits OEM del PHY antes y después (D0), si se tocaron */
} arranque;
/* La configuración del PHY desde la NVM (LCD por software), leída de la flash SPI en solo lectura (2026-12-20). */
#define LCD_GUARDADAS 24
static struct {
    bool tentado, lido;
    const char *erro;
    int banco;
    uint32_t palavras_banco, inicio, entradas, escritas, saltadas, falhas_flash;
    uint16_t smb_antes, smb_depois;
    uint32_t reg[LCD_GUARDADAS];
    uint16_t val[LCD_GUARDADAS];
    uint32_t guardadas;
} lcd;
static struct {
    uint32_t rx_bien, tx_bien, tx_cheia, rx_erro, mdio_falhas, swflag_falhas, tx_parado, enlaces;
    uint32_t perdidas_mpc, sem_buffer_rnbc;   /* tramas perdidas por falta de sitio (MPC) y sin descriptor libre (RNBC) */
    uint32_t reintento_d0a;   /* U7411: se reautonegoció sin los bits de fuera de D0a */
} diag;

static inline uint32_t le(uint32_t r) { return *(volatile uint32_t *)(regs + r); }
static inline void escreve(uint32_t r, uint32_t v) { *(volatile uint32_t *)(regs + r) = v; }
static inline void descarga(void) { (void)le(E1E_STATUS); }   /* las escrituras anteriores llegan a la tarjeta */

/* ------------------------------------------------------------ tiempo */

static inline uint64_t tsc(void)
{
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (uint64_t)hi << 32 | lo;
}

static uint32_t tsc_mhz(void) { return (hw_tsc_khz() + 999) / 1000; }

static void esperar_us(uint32_t us)
{
    uint32_t mhz = tsc_mhz();
    if (!mhz) { while (us--) porta_pausa(); return; }
    uint64_t fim = tsc() + (uint64_t)mhz * us;
    while (tsc() < fim) __asm__ volatile("pause");
}

static void esperar_ms(uint32_t ms) { while (ms--) esperar_us(1000); }

static uint32_t ms_desde(uint64_t t0)
{
    uint32_t mhz = tsc_mhz();
    return mhz ? (uint32_t)((tsc() - t0) / mhz / 1000) : 0;
}

/* Espera a que (registro & mascara) == valor, como mucho «us» microsegundos. */
static bool esperar_reg(uint32_t r, uint32_t mascara, uint32_t valor, uint32_t us, uint32_t *ultimo)
{
    uint32_t mhz = tsc_mhz();
    uint64_t fim = mhz ? tsc() + (uint64_t)mhz * us : 0;
    uint32_t voltas = us / 10 + 1, v;
    for (;;) {
        v = le(r);
        if ((v & mascara) == valor) break;
        if (mhz ? tsc() >= fim : voltas-- == 0) { if (ultimo) *ultimo = v; return false; }
        esperar_us(10);
    }
    if (ultimo) *ultimo = v;
    return true;
}

/* ------------------------------------------------------------ semáforo con el ME */

/* EXTCNF_CTRL.SWFLAG: primero esperar a que nadie lo tenga (100 ms), luego
 * pedirlo y comprobar que se quedó (1 s). La 82574 no lo necesita (sin ME). */
static bool swflag_pegar(void)
{
    if (!pch) return true;
    if (swflag_nosso++) return true;
    uint32_t v;
    if (!esperar_reg(E1E_EXTCNF_CTRL, E1E_EXTCNF_SWFLAG, 0, 100000, &v)) {
        if (diag.swflag_falhas++ < 4) klog("[E1000E] semaforo: ocupado 100 ms (EXTCNF_CTRL %08x FWSM %08x)\n", v, le(E1E_FWSM));
        swflag_nosso = 0;
        return false;
    }
    escreve(E1E_EXTCNF_CTRL, v | E1E_EXTCNF_SWFLAG);
    if (!esperar_reg(E1E_EXTCNF_CTRL, E1E_EXTCNF_SWFLAG, E1E_EXTCNF_SWFLAG, 1000000, &v)) {
        if (diag.swflag_falhas++ < 4) klog("[E1000E] semaforo: el ME no lo suelta en 1 s (EXTCNF_CTRL %08x FWSM %08x)\n", v, le(E1E_FWSM));
        escreve(E1E_EXTCNF_CTRL, le(E1E_EXTCNF_CTRL) & ~E1E_EXTCNF_SWFLAG);
        swflag_nosso = 0;
        return false;
    }
    return true;
}

static void swflag_soltar(void)
{
    if (!pch || swflag_nosso <= 0) return;
    if (--swflag_nosso) return;
    uint32_t v = le(E1E_EXTCNF_CTRL);
    if (v & E1E_EXTCNF_SWFLAG) escreve(E1E_EXTCNF_CTRL, v & ~E1E_EXTCNF_SWFLAG);
}

/* FWSM.RSPCIPHY: ¿permite el ME reiniciar el PHY? Se le dan hasta 300 ms. */
static bool reinicio_bloqueado(void)
{
    if (!pch) return false;
    return !esperar_reg(E1E_FWSM, E1E_FWSM_RSPCIPHY, E1E_FWSM_RSPCIPHY, 300000, 0);
}

/* ------------------------------------------------------------ PHY por MDIC (con el semáforo ya cogido) */

static bool mdic(uint32_t orden, uint32_t reg, uint32_t *saida)
{
    escreve(E1E_MDIC, orden);
    uint32_t v;
    bool ok = esperar_reg(E1E_MDIC, E1E_MDIC_READY, E1E_MDIC_READY, 100000, &v);
    if (pch) esperar_us(100);   /* tiempo entre operaciones: evita leer el dato anterior */
    if (!ok || !e1000e_mdic_ok(v, reg)) {
        if (diag.mdio_falhas++ < 6)
            klog("[E1000E] MDIO: %s del registro %u (dir %u) %s (MDIC %08x)\n", (orden & E1E_MDIC_OP_READ) ? "lectura" : "escritura",
                 reg & 0x1F, (orden >> 21) & 0x1F, ok ? "con error" : "sin respuesta en 100 ms", v);
        return false;
    }
    if (saida) *saida = v;
    return true;
}

static bool phy_pagina(uint32_t r)
{
    if (!e1000e_phy_precisa_pagina(fam, r)) return true;
    uint32_t dir = e1000e_phy_dir_pagina(fam);
    return mdic(e1000e_mdic_escrever(dir, E1E_PHY_PAGE_SELECT, e1000e_phy_valor_pagina(r)), E1E_PHY_PAGE_SELECT, 0);
}

static bool phy_le_l(uint32_t r, uint16_t *valor)
{
    *valor = 0xFFFF;
    if (!phy_pagina(r)) return false;
    uint32_t v;
    if (!mdic(e1000e_mdic_ler(e1000e_phy_dir(fam, r), E1E_PHY_NUM(r)), E1E_PHY_NUM(r), &v)) return false;
    *valor = (uint16_t)v;
    return true;
}

static bool phy_escreve_l(uint32_t r, uint16_t valor)
{
    if (!phy_pagina(r)) return false;
    return mdic(e1000e_mdic_escrever(e1000e_phy_dir(fam, r), E1E_PHY_NUM(r), valor), E1E_PHY_NUM(r), 0);
}

/* Las mismas, cogiendo el semáforo. */
static bool phy_le(uint32_t r, uint16_t *valor)
{
    if (!swflag_pegar()) { *valor = 0xFFFF; return false; }
    bool ok = phy_le_l(r, valor);
    swflag_soltar();
    return ok;
}


/* Registro EMI del PHY (dirección y dato por los registros 0x10/0x11 de la página 0). */
static bool emi_escreve_l(uint16_t endereco, uint16_t valor)
{
    return phy_escreve_l(E1E_EMI_ADDR, endereco) && phy_escreve_l(E1E_EMI_DATA, valor);
}

/* ------------------------------------------------------------ salida del ULP y del SMBus (I219) */

/* ¿Contesta el PHY por MDIO? (semáforo cogido) Si sí y no hay ME, deja el PHY y
 * el MAC fuera del modo SMBus forzado. */
static bool phy_acessivel_l(void)
{
    uint16_t a = 0xFFFF, b = 0xFFFF;
    bool ok = false;
    for (int i = 0; i < 2 && !ok; i++)
        ok = phy_le_l(E1E_MII_PHYID1, &a) && phy_le_l(E1E_MII_PHYID2, &b) && e1000e_phy_id_valido(a, b);
    if (!ok) return false;
    phy_id1 = a;
    phy_id2 = b;
    if (!(le(E1E_FWSM) & E1E_FWSM_FW_VALID)) {
        uint16_t smb;
        if (phy_le_l(E1E_CV_SMB_CTRL, &smb)) phy_escreve_l(E1E_CV_SMB_CTRL, (uint16_t)(smb & ~E1E_CV_SMB_FORCE_SMBUS));
        escreve(E1E_CTRL_EXT, le(E1E_CTRL_EXT) & ~E1E_CTRL_EXT_FORCE_SMBUS);
    }
    return true;
}

/* LANPHYPC: apaga y enciende la alimentación del PHY desde el MAC (lo saca del SMBus). */
static void conmutar_lanphypc(void)
{
    uint64_t t0 = tsc();
    uint32_t f3 = le(E1E_FEXTNVM3);
    escreve(E1E_FEXTNVM3, (f3 & ~E1E_FEXTNVM3_PHY_CFG_COUNTER_MASK) | E1E_FEXTNVM3_PHY_CFG_COUNTER_50MSEC);
    uint32_t c = le(E1E_CTRL);
    c = (c | E1E_CTRL_LANPHYPC_OVERRIDE) & ~E1E_CTRL_LANPHYPC_VALUE;
    escreve(E1E_CTRL, c);
    descarga();
    esperar_ms(1);
    escreve(E1E_CTRL, c & ~E1E_CTRL_LANPHYPC_OVERRIDE);
    descarga();
    /* hasta ~100 ms a que el MAC diga que terminó (LPCD) y 30 ms más */
    bool lpcd = esperar_reg(E1E_CTRL_EXT, E1E_CTRL_EXT_LPCD, E1E_CTRL_EXT_LPCD, 105000, 0);
    esperar_ms(30);
    arranque.lanphypc = true;
    arranque.ms_lanphypc = ms_desde(t0);
    klog("[E1000E] LANPHYPC conmutado en %u ms (%s)\n", arranque.ms_lanphypc, lpcd ? "LPCD visto" : "sin LPCD: se sigue");
}

/* Espera de la configuración básica tras un reinicio del PHY: 10 ms, luego
 * STATUS.LAN_INIT_DONE (hasta 300 ms) y borrar LAN_INIT_DONE y PHYRA. */
static void esperar_cfg_pch(void)
{
    uint64_t t0 = tsc();
    esperar_ms(10);
    bool ok = esperar_reg(E1E_STATUS, E1E_STATUS_LAN_INIT_DONE, E1E_STATUS_LAN_INIT_DONE, 300000, 0);
    arranque.ms_lan_init = ms_desde(t0);
    if (!ok) klog("[E1000E] LAN_INIT_DONE no llego en 300 ms (STATUS %08x): se sigue\n", le(E1E_STATUS));
    uint32_t s = le(E1E_STATUS);
    escreve(E1E_STATUS, s & ~(E1E_STATUS_LAN_INIT_DONE | E1E_STATUS_PHYRA));
}

/* Reinicio solo del PHY (CTRL.PHY_RST) con el semáforo; luego su espera. */
static void reiniciar_phy(void)
{
    if (reinicio_bloqueado()) {   /* como el reinicio genérico de em(4): nunca contra el ME */
        klog("[E1000E] el ME no deja reiniciar el PHY (FWSM %08x): no se reinicia\n", le(E1E_FWSM));
        return;
    }
    if (!swflag_pegar()) return;
    uint32_t c = le(E1E_CTRL);
    escreve(E1E_CTRL, c | E1E_CTRL_PHY_RST);
    descarga();
    esperar_us(100);
    escreve(E1E_CTRL, c & ~E1E_CTRL_PHY_RST);
    descarga();
    esperar_us(150);
    swflag_soltar();
    esperar_cfg_pch();
    arranque.phy_reiniciado = true;
}

/* Salida forzada del ULP. Con ME: se lo pide (H2ME) y se espera a que termine
 * (FWSM.ULP_CFG_DONE a 0, hasta 2,5 s). Sin ME: a mano en el PHY. */
static bool sair_ulp(void)
{
    uint64_t t0 = tsc();
    if (le(E1E_FWSM) & E1E_FWSM_FW_VALID) {
        escreve(E1E_H2ME, (le(E1E_H2ME) & ~E1E_H2ME_ULP) | E1E_H2ME_ENFORCE_SETTINGS);
        uint32_t f;
        bool ok = esperar_reg(E1E_FWSM, E1E_FWSM_ULP_CFG_DONE, 0, 2500000, &f);
        escreve(E1E_H2ME, le(E1E_H2ME) & ~E1E_H2ME_ENFORCE_SETTINGS);
        arranque.ms_ulp = ms_desde(t0);
        arranque.ulp = ok ? "el ME lo saco del ULP" : "el ME NO termino la salida del ULP (2,5 s)";
        klog("[E1000E] ULP: %s en %u ms (FWSM %08x)\n", arranque.ulp, arranque.ms_ulp, f);
        return ok;
    }
    if (!swflag_pegar()) { arranque.ulp = "sin semaforo"; return false; }
    conmutar_lanphypc();
    uint16_t v;
    if (!phy_le_l(E1E_CV_SMB_CTRL, &v)) {
        /* el MAC puede estar en modo PCIe: forzarlo a SMBus para hablar con el PHY */
        escreve(E1E_CTRL_EXT, le(E1E_CTRL_EXT) | E1E_CTRL_EXT_FORCE_SMBUS);
        esperar_ms(50);
        arranque.forzou_smbus = true;
        if (!phy_le_l(E1E_CV_SMB_CTRL, &v)) {
            swflag_soltar();
            arranque.ulp = "el PHY no contesta ni por SMBus";
            klog("[E1000E] ULP: %s\n", arranque.ulp);
            return false;
        }
    }
    phy_escreve_l(E1E_CV_SMB_CTRL, (uint16_t)(v & ~E1E_CV_SMB_FORCE_SMBUS));
    escreve(E1E_CTRL_EXT, le(E1E_CTRL_EXT) & ~E1E_CTRL_EXT_FORCE_SMBUS);
    /* al entrar en ULP el hardware apagó K1: encenderlo otra vez */
    if (phy_le_l(E1E_HV_PM_CTRL, &v)) phy_escreve_l(E1E_HV_PM_CTRL, (uint16_t)(v | E1E_HV_PM_CTRL_K1_ENABLE));
    if (phy_le_l(E1E_ULP_CONFIG1, &v)) {
        v = e1000e_ulp_config1_limpo(v);
        phy_escreve_l(E1E_ULP_CONFIG1, v);
        phy_escreve_l(E1E_ULP_CONFIG1, (uint16_t)(v | E1E_ULP_CONFIG1_START));
    }
    escreve(E1E_FEXTNVM7, le(E1E_FEXTNVM7) & ~E1E_FEXTNVM7_DISABLE_SMB_PERST);
    swflag_soltar();
    reiniciar_phy();
    esperar_ms(50);
    arranque.ms_ulp = ms_desde(t0);
    arranque.ulp = "salida a mano (sin ME)";
    klog("[E1000E] ULP: %s en %u ms\n", arranque.ulp, arranque.ms_ulp);
    return true;
}

/* Que el PHY conteste por MDIO: probar tal cual, con el MAC forzado a SMBus,
 * conmutando LANPHYPC y quitando el SMBus forzado. Luego reiniciar el PHY. */
static bool preparar_phy_pch(void)
{
    escreve(E1E_EXTCNF_CTRL, le(E1E_EXTCNF_CTRL) | E1E_EXTCNF_GATE_PHY_CFG);
    sair_ulp();   /* si falla, se intenta igualmente hablar con el PHY */
    if (!swflag_pegar()) { arranque.phy = "sin semaforo"; return false; }
    bool ok = phy_acessivel_l();
    arranque.phy = "contesto tal cual";
    if (!ok) {
        escreve(E1E_CTRL_EXT, le(E1E_CTRL_EXT) | E1E_CTRL_EXT_FORCE_SMBUS);
        esperar_ms(50);
        arranque.forzou_smbus = true;
        ok = phy_acessivel_l();
        arranque.phy = "contesto con el MAC en SMBus";
    }
    if (!ok) {
        if (reinicio_bloqueado()) {
            swflag_soltar();
            arranque.phy = "no contesta y el ME no deja conmutar LANPHYPC";
            klog("[E1000E] PHY: %s (FWSM %08x)\n", arranque.phy, le(E1E_FWSM));
            return false;
        }
        conmutar_lanphypc();
        ok = phy_acessivel_l();
        arranque.phy = "contesto tras LANPHYPC";
        if (!ok) {
            escreve(E1E_CTRL_EXT, le(E1E_CTRL_EXT) & ~E1E_CTRL_EXT_FORCE_SMBUS);
            ok = phy_acessivel_l();
            arranque.phy = "contesto tras LANPHYPC y sin SMBus";
        }
    }
    swflag_soltar();
    if (!ok) {
        arranque.phy = "NO contesta por MDIO";
        klog("[E1000E] PHY: %s (CTRL %08x CTRL_EXT %08x FWSM %08x)\n", arranque.phy, le(E1E_CTRL), le(E1E_CTRL_EXT), le(E1E_FWSM));
        return false;
    }
    klog("[E1000E] PHY %04x:%04x %s%s\n", phy_id1, phy_id2, arranque.phy,
         e1000e_phy_i219(phy_id1, phy_id2) ? " (el de las I217/I218/I219)" : " (no es el esperado 0154:00ax)");
    if (reinicio_bloqueado()) {
        klog("[E1000E] el ME no deja reiniciar el PHY (FWSM %08x): se sigue sin reiniciarlo\n", le(E1E_FWSM));
        return true;
    }
    reiniciar_phy();
    if (reinicio_bloqueado()) {
        klog("[E1000E] el ME bloquea el PHY tras reiniciarlo (FWSM %08x)\n", le(E1E_FWSM));
        return false;
    }
    return true;
}

/* ------------------------------------------------------------ NVM en la flash SPI (solo lectura) y configuración del PHY */

/* Un ciclo de LECTURA de 4 bytes de la región GbE de la flash (dirección en bytes dentro de la región). Como em(4)
 * (e1000_read_flash_data32_ich8lan): preparar (borrar error y acceso denegado, esperar a que no haya un ciclo en curso,
 * marcar «terminado»), poner el control (4 bytes, ciclo 0 = leer), la dirección, «adelante» y esperar «terminado» sin
 * error; hasta 10 intentos si hay error. Nunca otro tipo de ciclo: la flash no se escribe ni se borra. */
static bool flash_leitura32(uint32_t byte, uint32_t *dado)
{
    if (byte > 0x00FFFFFFu) return false;
    for (int intento = 0; intento < 10; intento++) {
        esperar_us(1);
        uint32_t st = le(E1E_FLASH_HSFSTS) & 0xFFFFu;
        if (!(st & E1E_HSFSTS_FLDESVALID)) { lcd.erro = "descriptor de la flash no valido"; return false; }
        st |= E1E_HSFSTS_FLCERR | E1E_HSFSTS_DAEL;
        escreve(E1E_FLASH_HSFSTS, st & 0xFFFFu);
        if (st & E1E_HSFSTS_FLCINPROG) {
            if (!esperar_reg(E1E_FLASH_HSFSTS, E1E_HSFSTS_FLCINPROG, 0, 500, 0)) { lcd.erro = "la flash esta ocupada"; return false; }
            st = le(E1E_FLASH_HSFSTS) & 0xFFFFu;
        }
        escreve(E1E_FLASH_HSFSTS, (st | E1E_HSFSTS_FLCDONE) & 0xFFFFu);
        uint32_t ctl = (le(E1E_FLASH_HSFSTS) >> 16) & ~0x0306u;   /* sin cuenta ni tipo de ciclo */
        ctl |= E1E_HSFCTL_4_BYTES;                                /* 4 bytes; tipo 0 = LEER */
        escreve(E1E_FLASH_HSFSTS, ctl << 16);
        escreve(E1E_FLASH_FADDR, byte);
        ctl = (le(E1E_FLASH_HSFSTS) >> 16) & ~0x0006u;           /* el tipo sigue siendo 0 (leer) */
        escreve(E1E_FLASH_HSFSTS, (ctl | E1E_HSFCTL_FLCGO) << 16);
        uint32_t v = 0;
        esperar_reg(E1E_FLASH_HSFSTS, E1E_HSFSTS_FLCDONE, E1E_HSFSTS_FLCDONE, 500, &v);
        if ((v & E1E_HSFSTS_FLCDONE) && !(v & E1E_HSFSTS_FLCERR)) { *dado = le(E1E_FLASH_FDATA0); return true; }
        lcd.falhas_flash++;
        if (!(v & E1E_HSFSTS_FLCERR)) { lcd.erro = "el ciclo de lectura de la flash no termino"; return false; }
    }
    lcd.erro = "la flash da error al leer (10 intentos)";
    return false;
}

/* Una palabra de la NVM (banco ya elegido): se lee la palabra doble alineada y se toma su mitad. */
static bool nvm_palavra(uint32_t palavra, uint16_t *v)
{
    uint32_t p = (lcd.banco > 0 ? lcd.palavras_banco : 0) + palavra, d;
    if (!flash_leitura32((p & ~1u) * 2u, &d)) return false;
    *v = (uint16_t)((p & 1u) ? d >> 16 : d);
    return true;
}

/* El banco válido de la NVM (e1000_valid_nvm_bank_detect_ich8lan de em(4) para SPT+: la firma de la palabra 0x13). */
static bool nvm_banco(void)
{
    lcd.palavras_banco = e1000e_nvm_banco_palavras(le(E1E_STRAP));
    for (int b = 0; b < 2; b++) {
        lcd.banco = b;
        uint16_t w;
        if (!nvm_palavra(E1E_NVM_PALAVRA_ASSINATURA, &w)) { lcd.banco = -1; return false; }
        if (e1000e_nvm_assinatura_ok(w)) return true;
    }
    lcd.banco = -1;
    lcd.erro = "ningun banco de la NVM tiene la firma valida";
    return false;
}

/* Registros de depuración del PHY (páginas 1-767): dirección 2, registro 16 = número (& 0x3F, como em(4)), 17 = dato. */
static bool phy_depuracao_escreve_l(uint32_t r, uint16_t valor)
{
    if (!mdic(e1000e_mdic_escrever(2, 16, (uint16_t)(r & 0x3Fu)), 16, 0)) return false;
    return mdic(e1000e_mdic_escrever(2, 17, valor), 17, 0);
}

/* e1000_sw_lcd_config_ich8lan de em(4), con el semáforo cogido: si la NVM lo pide, la dirección SMBus y los LED en el PHY
 * y luego la región extendida de configuración, leída de la flash SPI (solo lectura). Si algo de la flash falla, no se
 * escribe nada en el PHY a partir de ahí. Las entradas de la página 800 (despertar) se saltan y se cuentan. */
static void lcd_configurar_l(void)
{
    if (!(le(E1E_FEXTNVM) & E1E_FEXTNVM_SW_CONFIG_ICH8M)) return;
    uint32_t ext = le(E1E_EXTCNF_CTRL), n = E1E_EXTCNF_SIZE_ENTRADAS(le(E1E_EXTCNF_SIZE));
    lcd.tentado = true;
    lcd.erro = 0;
    lcd.entradas = n;
    lcd.inicio = e1000e_lcd_palavra_inicial(ext);
    lcd.escritas = lcd.saltadas = lcd.guardadas = 0;
    if (!n) { lcd.erro = "la region extendida esta vacia (EXTCNF_SIZE 0)"; return; }
    uint16_t v;
    uint32_t strap = le(E1E_STRAP);
    if (phy_le_l(E1E_HV_SMB_ADDR, &v)) {
        lcd.smb_antes = v;
        lcd.smb_depois = e1000e_smb_addr(v, strap);
        phy_escreve_l(E1E_HV_SMB_ADDR, lcd.smb_depois);
    }
    phy_escreve_l(E1E_HV_LED_CONFIG, (uint16_t)le(E1E_LEDCTL));
    if (lcd.banco < 0 || !lcd.lido) {
        if (!nvm_banco()) { klog("[E1000E] NVM: %s: sin configuracion del PHY desde la NVM\n", lcd.erro ? lcd.erro : "?"); return; }
        lcd.lido = true;
    }
    uint32_t pagina = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint16_t dado, end;
        if (!nvm_palavra(lcd.inicio + i * 2, &dado) || !nvm_palavra(lcd.inicio + i * 2 + 1, &end)) {
            klog("[E1000E] NVM: %s en la entrada %u de %u: se para\n", lcd.erro ? lcd.erro : "fallo de lectura", i, n);
            return;
        }
        uint32_t r;
        if (!e1000e_lcd_entrada(dado, end, &pagina, &r)) continue;
        if (lcd.guardadas < LCD_GUARDADAS) { lcd.reg[lcd.guardadas] = r; lcd.val[lcd.guardadas] = dado; lcd.guardadas++; }
        bool ok;
        if (e1000e_phy_pagina_despertar(r)) { lcd.saltadas++; continue; }
        else if (e1000e_phy_pagina_depuracao(r)) ok = phy_depuracao_escreve_l(r, dado);
        else ok = phy_escreve_l(r, dado);
        if (ok) lcd.escritas++; else lcd.saltadas++;
    }
    klog("[E1000E] NVM: banco %d (%u palabras), region extendida en la palabra 0x%x: %u entradas, %u escritas en el PHY, %u saltadas; "
         "SMBus %04x -> %04x\n", lcd.banco, lcd.palavras_banco, lcd.inicio, n, lcd.escritas, lcd.saltadas, lcd.smb_antes, lcd.smb_depois);
}

/* Los bits OEM del PHY para D0 (e1000_oem_bits_config_ich8lan de em(4), d0 = true), con el semáforo cogido: solo si la NVM
 * pide la configuración por software; sin LPLU ni «sin gigabit» salvo que PHY_CTRL los pida para D0, y reiniciando la
 * autonegociación si el ME deja reiniciar el PHY (an). */
static void oem_d0_l(bool an)
{
    if (!(le(E1E_FEXTNVM) & E1E_FEXTNVM_SW_CONFIG_ICH8M)) return;
    uint16_t o;
    uint32_t pc = le(E1E_PHY_CTRL);
    if (!phy_le_l(E1E_HV_OEM_BITS, &o)) { klog("[E1000E] bits OEM del PHY: no se pudieron leer\n"); return; }
    uint16_t n = e1000e_oem_d0(o, pc, an);
    bool ok = phy_escreve_l(E1E_HV_OEM_BITS, n);
    arranque.oem_antes = o;
    arranque.oem_depois = n;
    klog("[E1000E] bits OEM del PHY (D0): %04x -> %04x (PHY_CTRL %08x; LPLU %s, gigabit %s)%s\n", o, n, pc,
         (o & E1E_HV_OEM_LPLU) ? "quitado" : "no estaba", (o & E1E_HV_OEM_GBE_DIS) ? "permitido" : "ya permitido",
         ok ? "" : ": NO SE PUDO ESCRIBIR");
}

/* ------------------------------------------------------------ anillos */

static void preparar_anillos(void)
{
    memset(rx, 0, PAGINA);
    memset(tx, 0, PAGINA);
    for (int i = 0; i < N_RX; i++) *(uint32_t *)(rx + i * 16) = (uint32_t)(rx_buf + i * BUF);
    for (int i = 0; i < N_TX; i++) tx[i * 16 + 12] = E1E_TXD_STA_DD;   /* todos libres */
    rx_prox = tx_prox = 0;
}

/* SPT y posteriores: con descriptores a medias en la caché de la tarjeta (bit 8 del
 * registro 0xE4 de configuración), un reinicio la cuelga. Se vacían enviando un
 * descriptor de relleno y encendiendo un momento la recepción, pero sobre anillos
 * NUESTROS: con TCTL/RCTL parados se apuntan TDBA/RDBA a nuestra memoria (la de la
 * UEFI puede ser ya del kernel) y la recepción, sin descriptores libres (RDH = RDT),
 * no escribe nada. em(4) usa la base que tenga la tarjeta, que al arrancar es la de la
 * UEFI: así la escritura de vuelta de los descriptores en caché caería en memoria
 * ajena. Aquí los dos anillos ocupan la página ENTERA de descriptores (256), para que
 * cualquier escritura de vuelta, sea cual sea el índice que recuerde la tarjeta, caiga
 * dentro de ella. */
static void vaciar_anillos(void)
{
    escreve(E1E_FEXTNVM11, le(E1E_FEXTNVM11) | E1E_FEXTNVM11_DISABLE_MULR_FIX);
    uint32_t estado = pci_le32(&pci_e1e, E1E_PCICFG_DESC_RING_STATUS) & 0xFFFF;
    uint32_t tdlen = le(E1E_TDLEN);
    if (!e1000e_precisa_vaciar(estado, tdlen)) return;
    klog("[E1000E] la tarjeta pide vaciar los anillos (0xE4 = %04x, TDLEN %u, TCTL %08x RCTL %08x)\n", estado, tdlen,
         le(E1E_TCTL), le(E1E_RCTL));
    arranque.vaciado = true;
    memset(rx, 0, PAGINA);
    uint32_t tctl = le(E1E_TCTL);
    escreve(E1E_TCTL, tctl & ~E1E_TCTL_EN);
    descarga();
    escreve(E1E_TDBAL, (uint32_t)rx);
    escreve(E1E_TDBAH, 0);
    escreve(E1E_TDLEN, PAGINA);
    escreve(E1E_TDH, 0);
    escreve(E1E_TDT, 0);
    memset(tx_buf, 0, 512);
    e1000e_txd(rx, (uint32_t)tx_buf, 512, E1E_TXD_CMD_IFCS);
    __asm__ volatile("" ::: "memory");
    escreve(E1E_TCTL, tctl | E1E_TCTL_EN);
    escreve(E1E_TDT, 1);
    descarga();
    esperar_us(250);
    estado = pci_le32(&pci_e1e, E1E_PCICFG_DESC_RING_STATUS) & 0xFFFF;
    if (estado & E1E_FLUSH_DESC_REQUIRED) {
        uint32_t rctl = le(E1E_RCTL);
        escreve(E1E_RCTL, rctl & ~E1E_RCTL_EN);
        descarga();
        esperar_us(150);
        escreve(E1E_RDBAL, (uint32_t)rx);
        escreve(E1E_RDBAH, 0);
        escreve(E1E_RDLEN, PAGINA);
        escreve(E1E_RDH, 0);
        escreve(E1E_RDT, 0);                     /* ningún descriptor libre: no escribe tramas */
        uint32_t rxdctl = le(E1E_RXDCTL);
        escreve(E1E_RXDCTL, (rxdctl & 0xFFFFC000u) | 0x1Fu | 1u << 8 | 1u << 24);
        escreve(E1E_RCTL, rctl | E1E_RCTL_EN);
        descarga();
        esperar_us(150);
        escreve(E1E_RCTL, rctl & ~E1E_RCTL_EN);
        descarga();
    }
    klog("[E1000E] anillos vaciados (0xE4 ahora %04x)\n", pci_le32(&pci_e1e, E1E_PCICFG_DESC_RING_STATUS) & 0xFFFF);
    preparar_anillos();
}

/* ------------------------------------------------------------ reinicio del MAC */

static void reiniciar_mac(void)
{
    escreve(E1E_PBA, pch ? E1E_PBA_26K : E1E_PBA_20K);
    if (pch) vaciar_anillos();
    /* que no quede ninguna transacción PCIe a medias */
    uint64_t t0 = tsc();
    escreve(E1E_CTRL, le(E1E_CTRL) | E1E_CTRL_GIO_MASTER_DISABLE);
    if (!esperar_reg(E1E_STATUS, E1E_STATUS_GIO_MASTER_ENABLE, 0, 80000, 0))
        klog("[E1000E] el maestro PCIe no se paro en 80 ms (STATUS %08x): se sigue\n", le(E1E_STATUS));
    arranque.ms_mestre = ms_desde(t0);
    escreve(E1E_IMC, 0xFFFFFFFFu);
    escreve(E1E_RCTL, 0);
    escreve(E1E_TCTL, E1E_TCTL_PSP);
    descarga();
    esperar_ms(10);
    uint32_t c = le(E1E_CTRL);
    if (pch) {
        bool con_phy = !reinicio_bloqueado();
        if (con_phy) c |= E1E_CTRL_PHY_RST;   /* MAC y PHY a la vez */
        bool sem = swflag_pegar();
        /* La última lectura de EXTCNF_CTRL del semáforo puede coincidir con el reinicio global y
         * colgar el sistema: una lectura del espacio de configuración (el ID de fabricante),
         * escrita en STRAP (de solo lectura), obliga a que termine antes. Lo mismo después del
         * reinicio, antes de tocar ningún registro del MAC. Como em(4), e1000_reset_hw_ich8lan. */
        escreve(E1E_STRAP, pci_le32(&pci_e1e, 0x00) & 0xFFFF);
        escreve(E1E_CTRL, c | E1E_CTRL_RST);   /* sin leer nada después: colgaría la tarjeta */
        esperar_ms(20);
        escreve(E1E_STRAP, pci_le32(&pci_e1e, 0x00) & 0xFFFF);
        if (sem) {
            /* el reinicio suelta el semáforo; si no, se suelta a mano (era nuestro) */
            swflag_nosso = 0;
            uint32_t x = le(E1E_EXTCNF_CTRL);
            if (x & E1E_EXTCNF_SWFLAG) {
                klog("[E1000E] el semaforo sigue cogido tras el reinicio (EXTCNF_CTRL %08x): se suelta\n", x);
                escreve(E1E_EXTCNF_CTRL, x & ~E1E_EXTCNF_SWFLAG);
            }
        }
        if (con_phy) {
            esperar_cfg_pch();
            if (!reinicio_bloqueado()) {
                esperar_ms(10);
                /* borrar el aviso de despertar del anfitrión que deja el reinicio */
                uint16_t v;
                /* Como e1000_post_phy_reset_ich8lan de em(4): el aviso de despertar, la configuración del PHY desde la
                 * NVM (si la pide) y los bits OEM de D0. */
                arranque.lcd_por_software = (le(E1E_FEXTNVM) & E1E_FEXTNVM_SW_CONFIG_ICH8M) != 0;
                if (swflag_pegar()) {
                    if (phy_le_l(E1E_BM_PORT_GEN_CFG, &v)) phy_escreve_l(E1E_BM_PORT_GEN_CFG, (uint16_t)(v & ~E1E_BM_WUC_HOST_WU_BIT));
                    lcd_configurar_l();
                    oem_d0_l(true);
                    swflag_soltar();
                }
            }
        }
    } else {
        escreve(E1E_CTRL, c | E1E_CTRL_RST);
        esperar_ms(20);
        if (!esperar_reg(E1E_CTRL, E1E_CTRL_RST, 0, 100000, 0)) klog("[E1000E] CTRL.RST sigue a 1 tras 120 ms\n");
        if (!esperar_reg(E1E_EECD, E1E_EECD_AUTO_RD, E1E_EECD_AUTO_RD, 10000, 0))
            klog("[E1000E] la lectura de la NVM no termino en 10 ms (EECD %08x): se sigue\n", le(E1E_EECD));
    }
    escreve(E1E_IMC, 0xFFFFFFFFu);
    (void)le(E1E_ICR);
    if (pch) escreve(E1E_KABGTXD, le(E1E_KABGTXD) | E1E_KABGTXD_BGSQLBIAS);
}

/* ------------------------------------------------------------ programación */

static void programar_mac(void)
{
    uint8_t m[6];
    uint32_t ral = le(E1E_RAL0), rah = le(E1E_RAH0);
    e1000e_mac_de_regs(ral, rah, m);
    if ((rah & E1E_RAH_AV) && e1000e_mac_valida(m)) {
        memcpy(mac_atual, m, 6);
        origem_mac = "RAL/RAH, cargada de la NVM";
    } else if (e1000e_mac_valida(mac_bios)) {
        memcpy(mac_atual, mac_bios, 6);
        origem_mac = "la que dejo la BIOS";
    } else {
        uint32_t t = (uint32_t)tsc();
        uint8_t local[6] = { 0x02, 0x53, 0x47, (uint8_t)(t >> 16), (uint8_t)(t >> 8), (uint8_t)t };
        memcpy(mac_atual, local, 6);
        origem_mac = "ninguna parte (inventada, local)";
    }
    e1000e_mac_para_regs(mac_atual, &ral, &rah);
    escreve(E1E_RAL0, ral);
    escreve(E1E_RAH0, rah);
    for (int i = 0; i < 128; i++) escreve(E1E_MTA + 4 * i, 0);
}

static void programar(void)
{
    programar_mac();
    if (pch) {
        escreve(E1E_CTRL_EXT, le(E1E_CTRL_EXT) | E1E_CTRL_EXT_BIT22 | E1E_CTRL_EXT_PHYPDEN);
        escreve(E1E_TARC0, e1000e_tarc0_pch(le(E1E_TARC0)));
        escreve(E1E_TARC1, e1000e_tarc1_pch(le(E1E_TARC1), le(E1E_TCTL)));
        escreve(E1E_RFCTL, le(E1E_RFCTL) | E1E_RFCTL_NFSW_DIS | E1E_RFCTL_NFSR_DIS);
        escreve(E1E_PBECCSTS, le(E1E_PBECCSTS) | E1E_PBECCSTS_ECC_ENABLE);
        escreve(E1E_CTRL, le(E1E_CTRL) | E1E_CTRL_MEHE);
        escreve(E1E_FFLT_DBG, le(E1E_FFLT_DBG) | E1E_FFLT_DBG_DMA_CLK_UNGATE);
        escreve(E1E_TXDCTL1, e1000e_txdctl(le(E1E_TXDCTL1)));
        escreve(E1E_GCR, le(E1E_GCR) & ~E1E_GCR_NO_SNOOP_ALL);   /* DMA coherente con la caché */
    } else {
        escreve(E1E_GCR, le(E1E_GCR) | E1E_GCR_BIT22);
        escreve(E1E_GCR2, le(E1E_GCR2) | 1u);
        escreve(E1E_TARC0, e1000e_tarc0_82574(le(E1E_TARC0)));
    }
    escreve(E1E_TXDCTL0, e1000e_txdctl(le(E1E_TXDCTL0)));
    escreve(E1E_CTRL_EXT, le(E1E_CTRL_EXT) | E1E_CTRL_EXT_RO_DIS | E1E_CTRL_EXT_DRV_LOAD);

    /* enlace: el PHY decide la velocidad; sin forzarla y sin control de flujo */
    escreve(E1E_CTRL, (le(E1E_CTRL) | E1E_CTRL_SLU) & ~(E1E_CTRL_FRCSPD | E1E_CTRL_FRCDPX | E1E_CTRL_RFCE | E1E_CTRL_TFCE));

    preparar_anillos();
    escreve(E1E_RDBAL, (uint32_t)rx);
    escreve(E1E_RDBAH, 0);
    escreve(E1E_RDLEN, N_RX * 16);
    escreve(E1E_RDH, 0);
    escreve(E1E_RDT, N_RX - 1);
    escreve(E1E_RDTR, 0);
    escreve(E1E_TDBAL, (uint32_t)tx);
    escreve(E1E_TDBAH, 0);
    escreve(E1E_TDLEN, N_TX * 16);
    escreve(E1E_TDH, 0);
    escreve(E1E_TDT, 0);
    escreve(E1E_TIPG, e1000e_tipg_base());
    escreve(E1E_TCTL, e1000e_tctl());
    escreve(E1E_RCTL, e1000e_rctl());
    escreve(E1E_IMC, 0xFFFFFFFFu);   /* sin interrupciones: sondeo */
    (void)le(E1E_ICR);
    tdh_visto = 0;
    tx_parado_desde = 0;
    avisou_parado = false;
}

static void autonegociar(bool oem)
{
    /* PCH con «LCD por software» (FEXTNVM bit 27): los bits OEM ya se pusieron tras el reinicio del PHY; en el reintento
     * (oem) otra vez. Fuera del semáforo: reinicio_bloqueado() espera. */
    bool an = oem && pch && !reinicio_bloqueado();
    if (!swflag_pegar()) return;
    if (oem && pch) oem_d0_l(an);
    phy_escreve_l(E1E_MII_ANAR, e1000e_anar());
    uint16_t g;
    if (phy_le_l(E1E_MII_GTCR, &g)) phy_escreve_l(E1E_MII_GTCR, e1000e_gtcr(g));
    phy_escreve_l(E1E_MII_BMCR, E1E_BMCR_AUTOEN | E1E_BMCR_RESTART_AN);
    swflag_soltar();
}

/* Al subir el enlace, las erratas de las PCH que dependen de la velocidad. */
static void erratas_enlace(void)
{
    if (!pch || !enlace.enlace) return;
    bool emi;
    escreve(E1E_TIPG, e1000e_tipg_enlace(le(E1E_TIPG), enlace, &emi));
    if (!swflag_pegar()) return;
    emi_escreve_l(E1E_I217_RX_CONFIG, emi ? 1 : 0);
    uint16_t v, n;
    if (phy_le_l(E1E_PLL_CLOCK_GATE, &v)) phy_escreve_l(E1E_PLL_CLOCK_GATE, e1000e_pll_clock_gate(v, enlace.velocidade));
    if (enlace.velocidade == 1000 && phy_le_l(E1E_HV_PM_CTRL, &v))
        phy_escreve_l(E1E_HV_PM_CTRL, (uint16_t)(v | E1E_HV_PM_CTRL_K1_CLK_REQ));
    if (phy_le_l(E1E_PHY_REG_776_20, &v) && e1000e_reg776_20(v, enlace.velocidade, &n)) phy_escreve_l(E1E_PHY_REG_776_20, n);
    swflag_soltar();
    escreve(E1E_FEXTNVM4, e1000e_fextnvm4_beacon(le(E1E_FEXTNVM4)));
}

/* ------------------------------------------------------------ envío y recepción */

static bool enviar(const void *quadro, uint32_t n)
{
    if (!ligada || n > ETH_MAX) return false;
    uint8_t *d = tx + tx_prox * 16;
    if (!(((volatile uint8_t *)d)[12] & E1E_TXD_STA_DD)) { diag.tx_cheia++; return false; }
    memcpy(tx_buf + tx_prox * BUF, quadro, n);
    e1000e_txd(d, (uint32_t)(tx_buf + tx_prox * BUF), (uint16_t)n, E1E_TXD_CMD_EOP | E1E_TXD_CMD_IFCS | E1E_TXD_CMD_RS);
    tx_prox = (tx_prox + 1) % N_TX;
    __asm__ volatile("" ::: "memory");
    escreve(E1E_TDT, tx_prox);
    diag.tx_bien++;
    return true;
}

/* Enlace (cada segundo) y vigilancia del envío: si hay tramas pendientes y TDH no
 * se mueve en 3 s, se avisa una vez con los registros (no se reinicia solo). */
static void vigiar(void)
{
    diag.perdidas_mpc += le(E1E_MPC);        /* contadores que se borran al leerlos */
    diag.sem_buffer_rnbc += le(E1E_RNBC);
    e1000e_enlace_t e = e1000e_enlace_de_status(le(E1E_STATUS));
    if (e.enlace != enlace.enlace || e.velocidade != enlace.velocidade || e.completo != enlace.completo) {
        enlace = e;
        diag.enlaces++;
        if (e.enlace) klog("[E1000E] enlace: %u Mb/s %s\n", e.velocidade, e.completo ? "full-duplex" : "half-duplex");
        else klog("[E1000E] enlace: caido\n");
        erratas_enlace();
        static bool tentou_d0a;
        uint32_t pc = pch ? le(E1E_PHY_CTRL) : 0;
        uint32_t vb = bios.lido ? e1000e_enlace_de_status(bios.status).velocidade : 0;
        if (pch && e.enlace && !tentou_d0a && e1000e_reintentar_sem_nond0a(e.velocidade, vb, pc)) {
            tentou_d0a = true;
            uint16_t anar = 0, gtcr = 0, oem = 0;
            if (swflag_pegar()) {
                phy_le_l(E1E_MII_ANAR, &anar);
                phy_le_l(E1E_MII_GTCR, &gtcr);
                phy_le_l(E1E_HV_OEM_BITS, &oem);
                swflag_soltar();
            }
            klog("[E1000E] enlace a %u Mb/s y la UEFI lo tenia a %u: PHY_CTRL %08x (ANAR %04x GTCR %04x OEM %04x); se quitan LPLU y "
                 "«sin gigabit» de fuera de D0a y se autonegocia otra vez (una vez)\n", e.velocidade, vb, pc, anar, gtcr, oem);
            escreve(E1E_PHY_CTRL, pc & ~(E1E_PHY_CTRL_NOND0A_LPLU | E1E_PHY_CTRL_NOND0A_GBE));
            autonegociar(true);
            diag.reintento_d0a = 1;
        }
    }
    uint32_t tdh = le(E1E_TDH);
    bool pendente = tdh != tx_prox;
    if (!pendente || tdh != tdh_visto) { tdh_visto = tdh; tx_parado_desde = relogio_tiques(); avisou_parado = false; return; }
    if (!avisou_parado && relogio_tiques() - tx_parado_desde > 3 * TIQUES_POR_SEGUNDO) {
        avisou_parado = true;
        diag.tx_parado++;
        klog("[E1000E] envio atascado: TDH %u TDT %u, TCTL %08x STATUS %08x\n", tdh, tx_prox, le(E1E_TCTL), le(E1E_STATUS));
    }
}

static int receber(void *destino)
{
    if (!ligada) return 0;
    if ((int32_t)(relogio_tiques() - proximo_sondeo) >= 0) {
        proximo_sondeo = relogio_tiques() + TIQUES_POR_SEGUNDO;
        vigiar();
    }
    uint8_t *d = rx + rx_prox * 16;
    int n = e1000e_rxd((const uint8_t *)d, ETH_MAX);
    if (n == 0) return 0;
    __asm__ volatile("" ::: "memory");
    if (n > 0) { memcpy(destino, rx_buf + rx_prox * BUF, (uint32_t)n); diag.rx_bien++; }
    else diag.rx_erro++;
    d[12] = 0;
    escreve(E1E_RDT, rx_prox);
    rx_prox = (rx_prox + 1) % N_RX;
    return n;
}

static bool cabo(void) { return ligada && (le(E1E_STATUS) & E1E_STATUS_LU); }

static void diagnostico(char *s, uint32_t max)
{
    uint32_t k = 0;
#define POE(...) do { if (k < max) { int _r = snformatar(s + k, max - k, __VA_ARGS__); k += _r > 0 ? (uint32_t)_r : 0; } } while (0)
    if (!ligada) { POE("Intel e1000e: apagado (ver dmesg, lineas [E1000E])\n"); return; }
    bool i0 = int_salva_desliga();
    POE("Chip: %s (8086:%04x rev %02x), PHY %04x:%04x, MAC de %s\n", mod->nome, mod->modelo, revisao, phy_id1, phy_id2, origem_mac);
    POE("Enlace: %s", enlace.enlace ? "" : "no");
    if (enlace.enlace) POE("%u Mb/s %s", enlace.velocidade, enlace.completo ? "full-duplex" : "half-duplex");
    /* Con un solo semáforo para las cuatro lecturas (con las interrupciones apagadas, como mucho
     * 1,1 s si el ME lo tiene) y nunca a medias de otro acceso al PHY (el de la tarea de la red). */
    uint16_t bmcr = 0xFFFF, bmsr = 0xFFFF, anlpar = 0xFFFF, gtsr = 0xFFFF;
    if (swflag_nosso == 0 && swflag_pegar()) {
        phy_le_l(E1E_MII_BMCR, &bmcr);
        phy_le_l(E1E_MII_BMSR, &bmsr);
        phy_le_l(E1E_MII_ANLPAR, &anlpar);
        phy_le_l(E1E_MII_GTSR, &gtsr);
        swflag_soltar();
    }
    POE("; BMCR %04x BMSR %04x ANLPAR %04x GTSR %04x\n", bmcr, bmsr, anlpar, gtsr);
    POE("CTRL %08x STATUS %08x CTRL_EXT %08x RCTL %08x TCTL %08x TIPG %08x\n", le(E1E_CTRL), le(E1E_STATUS),
        le(E1E_CTRL_EXT), le(E1E_RCTL), le(E1E_TCTL), le(E1E_TIPG));
    if (pch)
        POE("ME: FWSM %08x H2ME %08x EXTCNF_CTRL %08x PHY_CTRL %08x FEXTNVM %08x FEXTNVM7 %08x\n", le(E1E_FWSM),
            le(E1E_H2ME), le(E1E_EXTCNF_CTRL), le(E1E_PHY_CTRL), le(E1E_FEXTNVM), le(E1E_FEXTNVM7));
    if (bios.lido)
        POE("BIOS: CTRL %08x STATUS %08x CTRL_EXT %08x FWSM %08x EXTCNF %08x H2ME %08x RCTL %08x TCTL %08x 0xE4 %04x PCI %04x\n",
            bios.ctrl, bios.status, bios.ctrl_ext, bios.fwsm, bios.extcnf, bios.h2me, bios.rctl, bios.tctl, bios.anel,
            bios.comando);
    if (pch)
        POE("Arranque: ULP %s (%u ms), PHY %s%s%s%s, LAN_INIT %u ms%s%s\n", arranque.ulp ? arranque.ulp : "-", arranque.ms_ulp,
            arranque.phy ? arranque.phy : "-", arranque.forzou_smbus ? ", SMBus forzado" : "",
            arranque.lanphypc ? ", LANPHYPC" : "", arranque.phy_reiniciado ? ", PHY reiniciado" : "", arranque.ms_lan_init,
            arranque.vaciado ? ", anillos vaciados" : "", arranque.lcd_por_software ? ", LCD por software PEDIDO" : "");
    if (pch && (arranque.oem_antes || arranque.oem_depois))   /* U7411, 2026-12-20: LPLU y «sin gigabit» daban 10 Mb/s */
        POE("PHY: bits OEM %04x -> %04x (LPLU %s, gigabit %s)\n", arranque.oem_antes, arranque.oem_depois,
            (arranque.oem_depois & E1E_HV_OEM_LPLU) ? "SI" : "no", (arranque.oem_depois & E1E_HV_OEM_GBE_DIS) ? "APAGADO" : "permitido");
    if (pch && lcd.tentado) {
        POE("NVM: %s; banco %d, %u entradas en la palabra 0x%x, %u escritas, %u saltadas, fallos de flash %u; SMBus %04x -> %04x\n",
            lcd.erro ? lcd.erro : "bien", lcd.banco, lcd.entradas, lcd.inicio, lcd.escritas, lcd.saltadas, lcd.falhas_flash,
            lcd.smb_antes, lcd.smb_depois);
        if (lcd.guardadas) {
            POE("NVM->PHY:");
            for (uint32_t i = 0; i < lcd.guardadas; i++) POE(" %u/%u=%04x", E1E_PHY_PAGINA(lcd.reg[i]), E1E_PHY_NUM(lcd.reg[i]), lcd.val[i]);
            POE("\n");
        }
    }
    if (pch && swflag_nosso == 0 && swflag_pegar()) {   /* el estado del PHY ahora (U7411: ¿quién limita la velocidad?) */
        uint16_t oem = 0xFFFF, smb = 0xFFFF, pm = 0xFFFF, cv = 0xFFFF, ulp = 0xFFFF, anar = 0xFFFF, gtcr = 0xFFFF, st2 = 0xFFFF, c18 = 0xFFFF;
        phy_le_l(E1E_HV_OEM_BITS, &oem);
        phy_le_l(E1E_HV_SMB_ADDR, &smb);
        phy_le_l(E1E_HV_PM_CTRL, &pm);
        phy_le_l(E1E_CV_SMB_CTRL, &cv);
        phy_le_l(E1E_ULP_CONFIG1, &ulp);
        phy_le_l(E1E_MII_ANAR, &anar);
        phy_le_l(E1E_MII_GTCR, &gtcr);
        phy_le_l(E1E_PHY_REG(0, 26), &st2);   /* estado 2 del PHY de las 82577 y posteriores (velocidad resuelta) */
        phy_le_l(E1E_PHY_REG(0, 18), &c18);   /* control 2 (MDI/MDIX) */
        swflag_soltar();
        POE("PHY ahora: OEM %04x SMB %04x PM_CTRL %04x CV_SMB %04x ULP1 %04x ANAR %04x GTCR %04x ST2 %04x CTRL2 %04x\n", oem, smb, pm,
            cv, ulp, anar, gtcr, st2, c18);
    }
    POE("Anillos: RX %u (RDH %u RDT %u), TX %u (TDH %u TDT %u)\n", rx_prox, le(E1E_RDH), le(E1E_RDT), tx_prox, le(E1E_TDH),
        le(E1E_TDT));
    if (diag.reintento_d0a) POE("Enlace: reautonegociado sin LPLU ni «sin gigabit» de fuera de D0a (PHY_CTRL)\n");
    POE("Driver: RX %u, TX %u (llena %u), RX con error %u, MDIO %u, semaforo %u, envio atascado %u, cambios de enlace %u\n",
        diag.rx_bien, diag.tx_bien, diag.tx_cheia, diag.rx_erro, diag.mdio_falhas, diag.swflag_falhas, diag.tx_parado,
        diag.enlaces);
    POE("RX perdidas en la tarjeta: sin sitio (MPC) %u, sin descriptor libre (RNBC) %u (anillo de %u)\n", diag.perdidas_mpc,
        diag.sem_buffer_rnbc, N_RX);
    int_restaura(i0);
#undef POE
}

/* ------------------------------------------------------------ detección y arranque */

static uint8_t cap_procurar(const pci_disp_t *d, uint8_t id)
{
    if (!(pci_le32(d, 0x04) & (1u << 20))) return 0;
    uint8_t c = (uint8_t)(pci_le32(d, 0x34) & 0xFC);
    for (int voltas = 0; c && voltas < 48; voltas++) {
        uint32_t cab = pci_le32(d, c);
        if ((cab & 0xFF) == id) return c;
        c = (uint8_t)((cab >> 8) & 0xFC);
    }
    return 0;
}

/* Solo lecturas (nunca el ICR: leerlo borra causas). */
static void ler_estado_bios(const pci_disp_t *d)
{
    bios.ctrl = le(E1E_CTRL);
    bios.status = le(E1E_STATUS);
    bios.ctrl_ext = le(E1E_CTRL_EXT);
    bios.rctl = le(E1E_RCTL);
    bios.tctl = le(E1E_TCTL);
    bios.tdlen = le(E1E_TDLEN);
    bios.rdlen = le(E1E_RDLEN);
    if (pch) {
        bios.fwsm = le(E1E_FWSM);
        bios.extcnf = le(E1E_EXTCNF_CTRL);
        bios.h2me = le(E1E_H2ME);
        bios.fextnvm7 = le(E1E_FEXTNVM7);
        bios.anel = pci_le32(d, E1E_PCICFG_DESC_RING_STATUS) & 0xFFFF;
    }
    bios.comando = pci_le32(d, 0x04) & 0xFFFF;
    uint32_t ral = le(E1E_RAL0), rah = le(E1E_RAH0);
    if (rah & E1E_RAH_AV) e1000e_mac_de_regs(ral, rah, mac_bios);
    bios.lido = true;
}

static bool alocar_memoria(void)
{
    if (rx) return true;
    uint32_t desc = memfisica_alocar(), desc_tx = memfisica_alocar();   /* una página para cada anillo */
    uint32_t brx = memfisica_alocar_seguidas(N_RX * BUF / PAGINA);
    uint32_t btx = memfisica_alocar_seguidas(N_TX * BUF / PAGINA);
    if (!desc || !desc_tx || !brx || !btx) { klog("[E1000E] sin memoria para los anillos\n"); return false; }
    rx = (uint8_t *)desc;
    tx = (uint8_t *)desc_tx;
    rx_buf = (uint8_t *)brx;
    tx_buf = (uint8_t *)btx;
    return true;
}

/* Si la UEFI dejó la recepción o el envío encendidos, sus anillos apuntan a memoria que
 * ya puede ser del kernel: se paran (solo los bits EN, como el primer paso del vaciado)
 * ANTES de dar el maestro de bus, para que la tarjeta no escriba ahí ni un byte. */
static void parar_dma_bios(void)
{
    uint32_t r = le(E1E_RCTL), t = le(E1E_TCTL);
    if (!(r & E1E_RCTL_EN) && !(t & E1E_TCTL_EN)) return;
    if (r & E1E_RCTL_EN) escreve(E1E_RCTL, r & ~E1E_RCTL_EN);
    if (t & E1E_TCTL_EN) escreve(E1E_TCTL, t & ~E1E_TCTL_EN);
    descarga();
    esperar_us(150);
    klog("[E1000E] la BIOS dejo %s%s%s encendidos: parados antes de dar el maestro de bus (RCTL %08x TCTL %08x)\n",
         (r & E1E_RCTL_EN) ? "la recepcion" : "", ((r & E1E_RCTL_EN) && (t & E1E_TCTL_EN)) ? " y " : "",
         (t & E1E_TCTL_EN) ? "el envio" : "", r, t);
}

static bool ligar(placa_t *p, const pci_disp_t *d)
{
    /* PCI: D0, memoria + maestro de bus, INTx apagado (se consulta a cada tic). El maestro
     * de bus, solo cuando la recepción y el envío que dejó la BIOS están parados. */
    int st = 0;
    if (cap_pm) {
        uint32_t pmcsr = pci_le32(d, (uint8_t)(cap_pm + 4));
        st = (int)(pmcsr & 3);
        if (st) {
            uint32_t bar0 = pci_le32(d, 0x10), cmd = pci_le32(d, 0x04);
            pci_escreve32(d, (uint8_t)(cap_pm + 4), pmcsr & ~3u);
            esperar_ms(10);
            if (pci_le32(d, 0x10) != bar0) pci_escreve32(d, 0x10, bar0);
            pci_escreve32(d, 0x04, cmd & 0xFFFF);
        }
    }
    uint32_t cmd = pci_le32(d, 0x04);
    pci_escreve32(d, 0x04, (cmd | 0x2 | (1u << 10)) & 0xFFFF);
    if (!regs) regs = (volatile uint8_t *)janela_mapear_tipo(bar_fis, E1E_REGS_BYTES, PG_PCD | PG_PWT);
    if (!regs) { klog("[E1000E] sin ventana para los registros\n"); pci_escreve32(d, 0x04, cmd & 0xFFFF); return false; }
    if (le(E1E_STATUS) == 0xFFFFFFFFu) {
        klog("[E1000E] la tarjeta no responde (STATUS ffffffff, comando %04x, D%d)\n", pci_le32(d, 0x04) & 0xFFFF, st);
        pci_escreve32(d, 0x04, cmd & 0xFFFF);
        return false;
    }
    if (!bios.lido) { ler_estado_bios(d); bios.comando = cmd & 0xFFFF; }
    if (!alocar_memoria()) { pci_escreve32(d, 0x04, cmd & 0xFFFF); return false; }
    parar_dma_bios();
    pci_escreve32(d, 0x04, (cmd | 0x6 | (1u << 10)) & 0xFFFF);
    klog("[E1000E] encendiendo %s: D%d -> D0, comando %04x -> %04x\n", mod->nome, st, cmd & 0xFFFF, pci_le32(d, 0x04) & 0xFFFF);

    memset(&arranque, 0, sizeof arranque);
    if (pch && !preparar_phy_pch()) {
        /* sin el maestro de bus si la BIOS lo dejó apagado: que no pueda hacer DMA */
        pci_escreve32(d, 0x04, (cmd & 0xFFFF) | (1u << 10));
        klog("[E1000E] el PHY no esta listo: el driver no se enciende (envio y recepcion parados, comando PCI %04x)\n",
             pci_le32(d, 0x04) & 0xFFFF);
        return false;
    }
    reiniciar_mac();
    if (!pch) {
        uint16_t a, b;
        if (phy_le(E1E_MII_PHYID1, &a) && phy_le(E1E_MII_PHYID2, &b)) { phy_id1 = a; phy_id2 = b; }
    }
    programar();
    autonegociar(false);
    enlace = e1000e_enlace_de_status(0);
    proximo_sondeo = relogio_tiques();
    ligada = true;
    memcpy(p->mac, mac_atual, 6);
    klog("[E1000E] MAC %02x:%02x:%02x:%02x:%02x:%02x (de %s), PHY %04x:%04x; anillos RX %08x TX %08x; "
         "esperando el enlace (autonegociacion)\n", mac_atual[0], mac_atual[1], mac_atual[2], mac_atual[3], mac_atual[4],
         mac_atual[5], origem_mac, phy_id1, phy_id2, (uint32_t)rx, (uint32_t)tx);
    p->enviar = enviar;
    p->receber = receber;
    p->cabo = cabo;
    p->atender = 0;
    p->diagnostico = diagnostico;
    return true;
}

bool e1000e_procurar(placa_t *p, bool ativar)
{
    pci_disp_t achados[4];
    int n = pci_procurar(0x02, 0x00, 0x00, achados, 4);
    pci_disp_t *d = 0;
    for (int i = 0; i < n && !d; i++)
        if ((mod = e1000e_modelo(achados[i].fabricante, achados[i].modelo)) != 0) d = &achados[i];
    if (!d) return false;
    pci_e1e = *d;
    fam = mod->familia;
    pch = e1000e_es_pch(fam);
    revisao = (uint8_t)pci_le32(d, 0x08);
    cap_pm = cap_procurar(d, 0x01);
    p->nome = "e1000e";
    p->descricao = mod->nome;
    p->pci = *d;
    p->experimental = !e1000e_confirmado(mod->modelo);
    p->irq = -1;   /* sondeo a cada tic (el I219 del Fujitsu no tiene línea INTx: IRQ 255) */
    uint32_t bar = pci_le32(d, 0x10);
    if (bar & 1) { klog("[E1000E] BAR0 %08x no es de memoria\n", bar); return false; }
    if ((bar & 6) == 4 && pci_le32(d, 0x14) != 0) {
        klog("[E1000E] BAR0 por encima de 4 GB (%08x:%08x): no se puede usar\n", pci_le32(d, 0x14), bar);
        return false;
    }
    bar_fis = bar & ~0xFu;
    if (!bar_fis) { klog("[E1000E] BAR0 sin asignar\n"); return false; }
    if (!ativar) {
        /* Solo leer: lo que dejó la BIOS, para que un dmesg diga en qué estado estaba. */
        bool despierta = !cap_pm || (pci_le32(d, (uint8_t)(cap_pm + 4)) & 3) == 0;
        bool memoria = (pci_le32(d, 0x04) & 2) != 0;
        if (despierta && memoria) {
            if (!regs) regs = (volatile uint8_t *)janela_mapear_tipo(bar_fis, E1E_REGS_BYTES, PG_PCD | PG_PWT);
            if (regs && le(E1E_STATUS) != 0xFFFFFFFFu) ler_estado_bios(d);
        }
        memcpy(p->mac, mac_bios, 6);
        klog("[E1000E] %02x:%02x.%x (%04x:%04x rev %02x) %s, BAR0 %08x, %s, MAC %02x:%02x:%02x:%02x:%02x:%02x (%s)\n",
             d->barramento, d->dispositivo, d->funcao, d->fabricante, d->modelo, revisao, mod->nome, bar_fis,
             bios.lido ? "D0 con memoria" : "dormida o sin memoria (no se lee nada)", p->mac[0], p->mac[1], p->mac[2],
             p->mac[3], p->mac[4], p->mac[5], p->experimental ? "experimental, sin activar" : "modelo probado: se enciende solo");
        if (bios.lido) {
            e1000e_enlace_t e = e1000e_enlace_de_status(bios.status);
            klog("[E1000E] estado de la BIOS: CTRL %08x STATUS %08x (enlace %s %u) CTRL_EXT %08x%s RCTL %08x TCTL %08x "
                 "TDLEN %u RDLEN %u\n", bios.ctrl, bios.status, e.enlace ? "si" : "no", e.velocidade, bios.ctrl_ext,
                 (bios.ctrl_ext & E1E_CTRL_EXT_FORCE_SMBUS) ? " (SMBus forzado)" : "", bios.rctl, bios.tctl, bios.tdlen,
                 bios.rdlen);
            if (pch)
                klog("[E1000E] ME: FWSM %08x (%s, ULP_CFG_DONE %u, RSPCIPHY %u) H2ME %08x EXTCNF_CTRL %08x (semaforo %s) "
                     "FEXTNVM7 %08x, 0xE4 %04x (%s)\n", bios.fwsm, (bios.fwsm & E1E_FWSM_FW_VALID) ? "firmware del ME en marcha" : "sin ME",
                     (bios.fwsm & E1E_FWSM_ULP_CFG_DONE) ? 1 : 0, (bios.fwsm & E1E_FWSM_RSPCIPHY) ? 1 : 0, bios.h2me,
                     bios.extcnf, (bios.extcnf & E1E_EXTCNF_SWFLAG) ? "COGIDO" : "libre", bios.fextnvm7, bios.anel,
                     e1000e_precisa_vaciar(bios.anel, bios.tdlen) ? "habra que vaciar los anillos" : "anillos limpios");
            if ((bios.rctl & E1E_RCTL_EN) || (bios.tctl & E1E_TCTL_EN))
                klog("[E1000E] aviso: la BIOS dejo la recepcion o el envio encendidos (DMA de la UEFI), maestro de bus %s "
                     "(comando %04x)\n", (bios.comando & 4) ? "ENCENDIDO" : "apagado", bios.comando);
        }
        return true;
    }
    return ligar(p, d);
}
