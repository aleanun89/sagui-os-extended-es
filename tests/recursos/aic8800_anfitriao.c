// SPDX-License-Identifier: GPL-2.0-or-later
/* aic8800_anfitriao.c - prueba en el anfitrión (ASan/UBSan) de kernel/rede/aic8800_logica.h (D499)
 * con un chip AIC8800D80 simulado: la ROM (memoria, bloques, arranque) y el FullMAC (las
 * confirmaciones del arranque, la búsqueda, la conexión). Lo usa tests/h499_aic8800.py.
 *
 *   aic8800_anfitriao [DIR_FIRMWARE_REAL]
 * Con una carpeta con el firmware de verdad (aic8800D80), además lee su tabla de parches y hace la
 * carga entera contra el chip simulado con esos ficheros. Sin ella, todo con ficheros sintéticos. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

static int fallos, oks;
#define CHECK(c, ...) do { if (c) { oks++; printf("ok "); printf(__VA_ARGS__); printf("\n"); } \
                           else { fallos++; printf("FALLO (%s:%d) ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char registro[1 << 16];
static void log_aic(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    size_t n = strlen(registro);
    if (n < sizeof registro - 256) vsnprintf(registro + n, sizeof registro - n, fmt, ap);
    va_end(ap);
}
#define AIC_LOG(...) log_aic(__VA_ARGS__)
#include "../../kernel/rede/aic8800_logica.h"

/* ---------------------------------------------------------- el chip simulado */

#define RAM_BASE 0x100000u
#define RAM_TAM  0x200000u          /* 0x100000-0x2FFFFF: firmware, parches, ADID */
static uint8_t ram[RAM_TAM];
static uint32_t regs_addr[4096], regs_val[4096];
static int nregs;
static uint8_t resp[8][2200];
static uint32_t nresp[8];
static int qresp;
static uint32_t inicio_app = 0, tipo_app = 0;
static int pedidos[0x2000];         /* cuántas veces llegó cada id */
static uint16_t tam_pedido[0x2000];
static uint32_t versao_fw = 0x06090101;
static int sem_resposta_a = -1;     /* id al que el chip no contesta (para probar el plazo) */
static uint8_t ultimo_connect[400], ultimo_key[64], ultimo_scan[400];
static int resultados_busca = 3;

static uint32_t l32(const uint8_t *b) { return aic_l32(b); }

static uint32_t mem_ler(uint32_t a)
{
    if (a >= RAM_BASE && a + 4 <= RAM_BASE + RAM_TAM) return l32(ram + (a - RAM_BASE));
    for (int i = nregs - 1; i >= 0; i--) if (regs_addr[i] == a) return regs_val[i];
    if (a == AIC_REG_CHIP) return 0xF3078820u;   /* el del pincho del mantenedor: U03, sin MCU */
    return 0;
}
static void mem_escr(uint32_t a, uint32_t v)
{
    if (a >= RAM_BASE && a + 4 <= RAM_BASE + RAM_TAM) { aic_p32(ram + (a - RAM_BASE), v); return; }
    if (nregs < 4096) { regs_addr[nregs] = a; regs_val[nregs] = v; nregs++; }
}

static void responder(uint16_t id, const void *par, uint16_t n)
{
    if (qresp >= 8) return;
    uint8_t *b = resp[qresp];
    uint32_t len = AIC_CAB_MSG + 4 + n;
    memset(b, 0, 16 + n + 4);
    aic_p16(b, (uint16_t)len);
    b[2] = AIC_USB_CFG_RESP;
    aic_p16(b + 4, id);
    aic_p16(b + 6, AIC_TASK_DRV);
    aic_p16(b + 8, (uint16_t)AIC_MSG_T(id));
    aic_p16(b + 10, n);
    aic_p32(b + 12, 0xADDEDE2Au);    /* el patrón que pone el firmware */
    if (n) memcpy(b + 16, par, n);
    nresp[qresp++] = len + 4;
}

/* Una baliza sintética para la búsqueda. */
static uint32_t baliza(uint8_t *q, const char *ssid, uint8_t canal, int rsn)
{
    uint32_t k = 0;
    memset(q, 0, 256);
    q[0] = 0x80;
    memset(q + 4, 0xFF, 6);
    uint8_t bssid[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, canal };
    memcpy(q + 10, bssid, 6);
    memcpy(q + 16, bssid, 6);
    k = 24 + 8;
    q[k++] = 100; q[k++] = 0;                 /* intervalo */
    q[k++] = rsn ? 0x11 : 0x01; q[k++] = 0;   /* ESS (+ privacidad) */
    q[k++] = 0; q[k++] = (uint8_t)strlen(ssid); memcpy(q + k, ssid, strlen(ssid)); k += (uint32_t)strlen(ssid);
    q[k++] = 3; q[k++] = 1; q[k++] = canal;
    return k;
}

/* Lo que el chip hace con un mensaje. */
static void chip_msg(uint16_t id, const uint8_t *p, uint16_t n)
{
    if (id < 0x2000) { pedidos[id]++; tam_pedido[id] = n; }
    if ((int)id == sem_resposta_a) return;
    uint8_t c[64];
    memset(c, 0, sizeof c);
    switch (id) {
    case AIC_DBG_MEM_READ_REQ: {
        uint32_t a = l32(p), v = mem_ler(a);
        if (a == AIC_RAM_FMAC_U02 + 0x1C) v = versao_fw;
        if (a == AIC_RAM_FMAC_U02 + 0x198) v = 0x00200000;                 /* config_base */
        if (a == AIC_RAM_FMAC_U02 + 0x198 + 8) v = 0x00201000;             /* aic_patch_str_base */
        if (a == AIC_RAM_FMAC_U02 + 0x198 + 12) v = 0x001E8000;            /* patch_buff_base */
        aic_p32(c, a); aic_p32(c + 4, v);
        responder(AIC_DBG_MEM_READ_CFM, c, 8);
        break;
    }
    case AIC_DBG_MEM_WRITE_REQ:
        mem_escr(l32(p), l32(p + 4));
        memcpy(c, p, 8);
        responder(AIC_DBG_MEM_WRITE_CFM, c, 8);
        break;
    case AIC_DBG_MEM_BLOCK_WRITE_REQ: {
        uint32_t a = l32(p), t = l32(p + 4);
        if (n != 8 + 1024 || t > 1024) { aic_p32(c, 1); responder(AIC_DBG_MEM_BLOCK_WRITE_CFM, c, 4); break; }
        if (a >= RAM_BASE && a + t <= RAM_BASE + RAM_TAM) memcpy(ram + (a - RAM_BASE), p + 8, t);
        responder(AIC_DBG_MEM_BLOCK_WRITE_CFM, c, 4);
        break;
    }
    case AIC_DBG_START_APP_REQ:
        inicio_app = l32(p); tipo_app = l32(p + 4);
        break;
    case AIC_MM_SET_STACK_START_REQ: c[0] = 1; c[1] = 0x20; responder(AIC_MM_SET_STACK_START_CFM, c, 2); break;
    case AIC_MM_GET_FW_VERSION_REQ: { const char *v = "sim 6.9.1.1"; c[0] = (uint8_t)strlen(v); memcpy(c + 1, v, strlen(v));
        responder(AIC_MM_GET_FW_VERSION_CFM, c, 64); break; }
    case AIC_MM_SET_TXPWR_IDX_LVL_REQ: responder(AIC_MM_SET_TXPWR_IDX_LVL_CFM, c, 1); break;
    case AIC_MM_SET_RF_CALIB_REQ: aic_p32(c, 0x11110000); aic_p32(c + 8, 0x22220000); responder(AIC_MM_SET_RF_CALIB_CFM, c, 16); break;
    case AIC_MM_GET_MAC_ADDR_REQ: { uint8_t m[6] = { 0x88, 0x00, 0x33, 0x77, 0x10, 0x99 }; memcpy(c, m, 6);
        responder(AIC_MM_GET_MAC_ADDR_CFM, c, 6); break; }
    case AIC_MM_RESET_REQ: responder(AIC_MM_RESET_CFM, c, 0); break;
    case AIC_MM_VERSION_REQ: aic_p32(c, 0x0A0B0C0D); aic_p32(c + 12, 0x01020304); aic_p16(c + 24, 32); c[26] = 4;
        responder(AIC_MM_VERSION_CFM, c, 28); break;
    case AIC_ME_CONFIG_REQ: responder(AIC_ME_CONFIG_CFM, c, 0); break;
    case AIC_ME_CHAN_CONFIG_REQ: responder(AIC_ME_CHAN_CONFIG_CFM, c, 0); break;
    case AIC_MM_START_REQ: responder(AIC_MM_START_CFM, c, 1); break;
    case AIC_MM_ADD_IF_REQ: c[0] = 0; c[1] = 2; responder(AIC_MM_ADD_IF_CFM, c, 2); break;
    case AIC_SCANU_START_REQ: {
        memcpy(ultimo_scan, p, n < sizeof ultimo_scan ? n : sizeof ultimo_scan);
        responder(AIC_SCANU_START_CFM_ADD, c, 0);
        for (int i = 0; i < resultados_busca; i++) {
            static uint8_t r[400];
            memset(r, 0, sizeof r);
            uint32_t k = baliza(r + 12, i == 0 ? "Casa" : i == 1 ? "Vecino" : "Otra", (uint8_t)(1 + 5 * i), i != 2);
            aic_p16(r, (uint16_t)k);
            aic_p16(r + 2, 0x0080);
            aic_p16(r + 4, (uint16_t)(2412 + 25 * i));
            r[9] = (uint8_t)(int8_t)(-40 - 10 * i);
            responder(AIC_SCANU_RESULT_IND, r, (uint16_t)(12 + k));
        }
        c[0] = 2; c[1] = 0; c[2] = (uint8_t)resultados_busca;
        responder(AIC_SCANU_START_CFM, c, 3);
        break;
    }
    case AIC_SM_CONNECT_REQ: {
        memcpy(ultimo_connect, p, n < sizeof ultimo_connect ? n : sizeof ultimo_connect);
        responder(AIC_SM_CONNECT_CFM, c, 1);
        static uint8_t ind[852];
        memset(ind, 0, sizeof ind);
        memcpy(ind + 2, p + 34, 6);
        ind[9] = p[61]; ind[10] = 5; ind[12] = 1;
        aic_p16(ind + 820, 7);
        aic_p16(ind + 824, aic_l16(p + 40));
        responder(AIC_SM_CONNECT_IND, ind, 852);
        break;
    }
    case AIC_MM_KEY_ADD_REQ: memcpy(ultimo_key, p, n < 64 ? n : 64); c[0] = 0; c[1] = 9; responder(AIC_MM_KEY_ADD_CFM, c, 2); break;
    default: break;
    }
}

static int sim_enviar(void *ctx, const uint8_t *b, uint32_t n)
{
    (void)ctx;
    if (n < 16) return -1;
    uint32_t len = aic_l16(b) & 0xFFF;
    if (b[2] != AIC_USB_CFG_RESP || len != n - 4) return -1;   /* longitud = desde el byte 4 */
    if (aic_l16(b + 12) != AIC_TASK_DRV) return -1;
    uint16_t np = aic_l16(b + 14);
    if ((uint32_t)np + 16 != n) return -1;
    if (aic_l16(b + 10) != AIC_MSG_T(aic_l16(b + 8))) return -1;   /* el destino es la tarea del id */
    chip_msg(aic_l16(b + 8), b + 16, np);
    return 0;
}

/* Cada lectura devuelve la siguiente respuesta; con «agrupar», dos seguidas en una transferencia. */
static int agrupar;
static int sim_receber(void *ctx, uint8_t *b, uint32_t max, uint32_t ms)
{
    (void)ctx; (void)ms;
    if (!qresp) return 0;
    uint32_t n = 0;
    int tomar = agrupar && qresp > 1 ? 2 : 1;
    for (int k = 0; k < tomar; k++) {
        uint32_t t = (nresp[0] + 3) & ~3u;
        if (n + t > max) break;
        memset(b + n, 0, t);
        memcpy(b + n, resp[0], nresp[0]);
        n += t;
        for (int i = 1; i < qresp; i++) { memcpy(resp[i - 1], resp[i], nresp[i]); nresp[i - 1] = nresp[i]; }
        qresp--;
    }
    return (int)n;
}

/* Ficheros: sintéticos o de una carpeta. */
static const char *dir_real;
static uint8_t tabla_sint[2048];
static uint32_t ntabla_sint;
static int sim_ler(void *ctx, const char *nome, uint8_t **d, uint32_t *n)
{
    (void)ctx;
    if (dir_real) {
        char r[512];
        snprintf(r, sizeof r, "%s/%s", dir_real, nome);
        FILE *f = fopen(r, "rb");
        if (!f) return -1;
        fseek(f, 0, SEEK_END);
        long t = ftell(f);
        fseek(f, 0, SEEK_SET);
        *d = malloc((size_t)t);
        *n = (uint32_t)fread(*d, 1, (size_t)t, f);
        fclose(f);
        return 0;
    }
    if (!strcmp(nome, "fw_patch_table_8800d80_u02.bin")) {
        *d = malloc(ntabla_sint); memcpy(*d, tabla_sint, ntabla_sint); *n = ntabla_sint; return 0;
    }
    uint32_t t = !strcmp(nome, "fmacfw_8800d80_u02.bin") ? 358072 : !strcmp(nome, "fw_patch_8800d80_u02.bin") ? 32700 :
                 !strcmp(nome, "fw_adid_8800d80_u02.bin") ? 1708 : !strcmp(nome, "fw_patch_8800d80_u02_ext0.bin") ? 16136 : 0;
    if (!t) return -1;
    *d = malloc(t);
    for (uint32_t i = 0; i < t; i++) (*d)[i] = (uint8_t)(i * 7 + nome[3]);
    *n = t;
    return 0;
}
static void sim_soltar(void *ctx, uint8_t *d) { (void)ctx; free(d); }
static void sim_esperar(void *ctx, uint32_t ms) { (void)ctx; (void)ms; }

/* Una tabla como la de verdad (mismas secciones y direcciones). */
static void montar_tabla(void)
{
    uint8_t *t = tabla_sint;
    uint32_t k = 0;
    memset(t, 0, sizeof tabla_sint);
    memcpy(t, "AICBT_PT_TAG", 12); k = 16;
    #define SEC(nome, tipo, ...) do { static const uint32_t v[] = { __VA_ARGS__ }; uint32_t np = (uint32_t)(sizeof v / 8); \
        memset(t + k, 0, 16); memcpy(t + k, nome, strlen(nome)); aic_p32(t + k + 16, tipo); aic_p32(t + k + 20, np); k += 24; \
        for (uint32_t i = 0; i < 2 * np; i++) { aic_p32(t + k, v[i]); k += 4; } } while (0)
    SEC("AICBT_PINF_T", 0, 0x1e7e9c, 0x201940, 0x1e7ea0, 0x1e0000, 0x40500150, 1, 0x40500150, 1, 1, 1, 0, 0x20b43c);
    SEC("AICBT_TRAP_T", 1, 0x20f600, 0xf0223201, 0x40690000, 0x9f5fc);
    SEC("AICBT_MODE_T", 3, 0x201fd4, 0, 0x201fd8, 0, 0x201fd0, 0xff, 0x201fc8, 5, 0x201fc4, 2, 0x201fe8, 0xe1000, 0x201fe4, 0,
        0x201fdc, 0, 0x201fe0, 0x5f2f7f2f);
    SEC("AICBT_POWER_ON", 4, 0x40500128, 0x80);
    SEC("AICBT_VER_INFO", 6, 0x7541202d, 0x31302067, 0, 0);
    ntabla_sint = k;
}

static aic_t a;
static void novo_aic(void)
{
    memset(&a, 0, sizeof a);
    a.es = (aic_es_t){ 0, sim_enviar, sim_receber, sim_ler, sim_soltar, sim_esperar };
}

static void prueba_formatos(void)
{
    CHECK(aic_identidade(0xA69C, 0x8D80) == AIC_ROM && aic_identidade(0xA69C, 0x8D81) == AIC_FMAC &&
          aic_identidade(0xA69C, 0x8D83) == AIC_FMAC && aic_identidade(0x0BDA, 0x8179) == AIC_NINGUNO &&
          aic_identidade(0x1111, 0x1111) == AIC_NINGUNO, "identidades USB");
    CHECK(aic_cd_por_cadenas("AIC", "88M80") && aic_cd_por_cadenas("AIC MSC", "x") && !aic_cd_por_cadenas("Realtek", "DISK") &&
          !aic_cd_por_cadenas("", ""), "CD virtual por las cadenas (AIC / 88M80) y no un Realtek");
    uint8_t inq[36];
    memset(inq, ' ', 36);
    memcpy(inq + 8, "LGX     ", 8); memcpy(inq + 16, "WIFI6           ", 16);
    CHECK(aic_cd_por_inquiry(inq, 36), "INQUIRY «LGX» / «WIFI6»");
    memcpy(inq + 8, "Realtek ", 8); memcpy(inq + 16, "Driver Storage  ", 16);
    CHECK(!aic_cd_por_inquiry(inq, 36) && !aic_cd_por_inquiry(inq, 20), "INQUIRY de un Realtek no");
    uint8_t cbw[31];
    aic_cbw_troca(cbw, 7);
    static const uint8_t esperado[31] = { 0x55, 0x53, 0x42, 0x43, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0xFD,
                                          0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xF2 };
    CHECK(!memcmp(cbw, esperado, 31), "CBW del cambio de modo (FD..F2, sin datos), el que funcionó en el pincho");
    /* El mensaje que se mandó al pincho real y su respuesta, tal cual (2026-11-27). */
    uint8_t b[64], par[4];
    aic_p32(par, 0x40500000);
    uint32_t n = aic_msg_montar(b, sizeof b, AIC_DBG_MEM_READ_REQ, AIC_TASK_DBG, par, 4);
    static const uint8_t real_tx[20] = { 0x10, 0, 0x11, 0, 0, 0, 0, 0, 0x00, 0x04, 0x01, 0, 0x64, 0, 0x04, 0, 0, 0, 0x50, 0x40 };
    CHECK(n == 20 && !memcmp(b, real_tx, 20), "DBG_MEM_READ_REQ como el del pincho real");
    static const uint8_t real_rx[24] = { 0x14, 0, 0x11, 0, 0x01, 0x04, 0x64, 0, 0x01, 0, 0x08, 0, 0x2a, 0xde, 0xde, 0xad,
                                         0, 0, 0x50, 0x40, 0x20, 0x88, 0x07, 0xf3 };
    uint32_t pos = 0;
    aic_pacote_t p;
    int r = aic_rx_proximo(real_rx, 24, &pos, &p);
    CHECK(r == 1 && p.tipo == AIC_USB_CFG_RESP && p.id == AIC_DBG_MEM_READ_CFM && p.npar == 8 && aic_l32(p.par) == 0x40500000 &&
          aic_l32(p.par + 4) == 0xF3078820 && pos == 24, "respuesta real: DBG_MEM_READ_CFM, registro f3078820");
    CHECK(aic_rx_proximo(real_rx, 24, &pos, &p) == 0, "y nada más detrás");
    CHECK(aic_msg_montar(b, 10, AIC_DBG_MEM_READ_REQ, AIC_TASK_DBG, par, 4) == 0, "un mensaje que no cabe no se monta");
}

static void prueba_tabla(const uint8_t *d, uint32_t n, bool real)
{
    aic_pt_t t;
    int r = aic_pt_ler(d, n, &t);
    CHECK(r == 0 && t.tem_inf && t.addr_adid == 0x201940 && t.addr_patch == 0x1e0000 && t.n_ext == 1 && t.ext_id[0] == 0 &&
          t.ext_addr[0] == 0x20b43c && t.inf_pares == 4, "%s: tabla de parches (ADID 201940, parche 1e0000, ext0 en 20b43c)",
          real ? "firmware real" : "sintética");
    CHECK(t.nsec >= 5 && !strncmp(t.versao, "- Aug 01", 8), "secciones %d, versión «%s»", t.nsec, t.versao);
    /* Cortada, sin etiqueta, con pares imposibles: no debe leer de más (ASan) ni aceptarla. */
    CHECK(aic_pt_ler(d, 10, &t) < 0, "tabla corta");
    uint8_t *x = malloc(n);
    memcpy(x, d, n);
    x[0] = 'X';
    CHECK(aic_pt_ler(x, n, &t) < 0, "sin la etiqueta");
    memcpy(x, d, n);
    aic_p32(x + 16 + 20, 0x7FFFFFFF);
    CHECK(aic_pt_ler(x, n, &t) < 0, "pares imposibles");
    for (uint32_t c = 16; c < n; c += 7) { (void)aic_pt_ler(d, c, &t); }
    free(x);
    oks++;
    printf("ok tablas cortadas en todos los tamaños sin leer de más\n");
}

static void prueba_carga(bool real)
{
    memset(ram, 0, sizeof ram);
    nregs = 0;
    qresp = 0;
    inicio_app = tipo_app = 0;
    memset(pedidos, 0, sizeof pedidos);
    novo_aic();
    registro[0] = 0;
    agrupar = 0;
    int r = aic_carregar(&a);
    CHECK(r == 0, "%s: carga entera (%s%s%s)", real ? "firmware real" : "sintética", a.passo, r ? ": " : "", r ? a.motivo : "");
    CHECK(inicio_app == AIC_RAM_FMAC_U02 && tipo_app == AIC_START_APP_AUTO && pedidos[AIC_DBG_START_APP_REQ] == 1,
          "DBG_START_APP a 120000, tipo AUTO, una vez");
    CHECK(a.chip_id == AIC_REV_U03 && !a.chip_h && !a.mcu, "chip U03 (no H, sin MCU) como el del mantenedor");
    /* Lo subido está donde dice la tabla y es lo de los ficheros. */
    uint8_t *f; uint32_t nf;
    if (sim_ler(0, "fmacfw_8800d80_u02.bin", &f, &nf) == 0) {
        CHECK(!memcmp(ram + (AIC_RAM_FMAC_U02 - RAM_BASE), f, nf), "fmacfw en 120000, %u bytes iguales", nf);
        free(f);
    }
    if (sim_ler(0, "fw_patch_8800d80_u02_ext0.bin", &f, &nf) == 0) {
        CHECK(!memcmp(ram + (0x20b43c - RAM_BASE), f, nf), "parche ext0 en 20b43c");
        free(f);
    }
    if (sim_ler(0, "fw_patch_8800d80_u02.bin", &f, &nf) == 0) {
        /* la INF escribe luego en 1e7e9c y 1e7ea0 (dentro del parche): se compara lo de antes */
        bool ok = !memcmp(ram + (0x1e0000 - RAM_BASE), f, nf < 0x7E9C ? nf : 0x7E9C);
        free(f);
        CHECK(ok, "parche del Bluetooth en 1e0000");
    }
    /* BTMODE con los valores del driver de Linux (btport 1 = USB, baudios 1500000, potencia 6f2f). */
    CHECK(mem_ler(0x201fc4) == 1 && mem_ler(0x201fe8) == 1500000 && mem_ler(0x201fe0) == 0x6F2F && mem_ler(0x201fc8) == 5 &&
          mem_ler(0x201fd4) == 1 && mem_ler(0x201fd8) == 0xFFFFFFFFu, "sección BTMODE con los valores del 8800D80");
    CHECK(mem_ler(0x1e7e9c) == 0x201940 && mem_ler(0x1e7ea0) == 0x1e0000 && mem_ler(0x40500150) == 1, "los 4 pares de la INF");
    /* patch_config: magias, cuenta 3 y la tabla de ajustes en patch_buff_base (versión > 06090100). */
    CHECK(mem_ler(0x00201000) == AIC_PATCH_MAGIC && mem_ler(0x00201008) == AIC_PATCH_MAGIC2 && mem_ler(0x0020100C) == 3 &&
          mem_ler(0x00201004) == 0x001E8000, "ajustes: PTCH/HCTP, 3 pares desde patch_buff_base");
    CHECK(mem_ler(0x001E8000) == 0x00200000 + 0xB4 && mem_ler(0x001E8004) == 0xF3010000 && mem_ler(0x001E8010) == 0x00200188 &&
          mem_ler(0x001E8014) == 1, "tabla de ajustes (2,4 GHz, user_ext_flags)");
    CHECK(strstr(registro, "revisión U03") && strstr(registro, "se arranca"), "el registro dice la revisión y el arranque");
    /* Firmware viejo (<= 06090100): los ajustes van a 1D7000. */
    if (!real) {
        memset(ram, 0, sizeof ram); nregs = 0; qresp = 0; novo_aic();
        versao_fw = 0x06090100;
        CHECK(aic_carregar(&a) == 0 && mem_ler(0x00201004) == 0x001D7000, "firmware viejo: ajustes en 1D7000");
        versao_fw = 0x06090101;
        /* Sin respuesta a un bloque: falla en ese paso con el plazo, sin colgarse. */
        memset(ram, 0, sizeof ram); nregs = 0; qresp = 0; novo_aic();
        sem_resposta_a = AIC_DBG_MEM_BLOCK_WRITE_REQ;
        r = aic_carregar(&a);
        sem_resposta_a = -1;
        CHECK(r < 0 && a.sem_resposta == 1 && !strcmp(a.passo, "fw_adid_8800d80_u02.bin"), "sin confirmación: fallo en «%s» (%s)",
              a.passo, a.motivo);
        /* Tabla de parches vacía. */
        memset(ram, 0, sizeof ram); nregs = 0; qresp = 0; novo_aic();
        ntabla_sint = 0;
        r = aic_carregar(&a);
        CHECK(r < 0, "tabla vacía: fallo (%s)", a.motivo);
        montar_tabla();
        /* Respuestas agrupadas de dos en dos en una transferencia. */
        memset(ram, 0, sizeof ram); nregs = 0; qresp = 0; novo_aic();
        agrupar = 1;
        r = aic_carregar(&a);
        agrupar = 0;
        CHECK(r == 0, "con dos respuestas por transferencia también");
    }
}

static int ind_vistas, resultados_vistos, conexoes;
static void ver_ind(void *ctx, const aic_pacote_t *p)
{
    (void)ctx;
    ind_vistas++;
    aic_resultado_t r;
    aic_conexao_t c;
    if (aic_resultado(p, &r)) {
        resultados_vistos++;
        if (resultados_vistos == 1)
            CHECK(r.n > 36 && r.q[0] == 0x80 && aic_canal_de(r.freq) == 1 && r.rssi == -40 && r.q[36] == 0 && r.q[37] == 4 &&
                  !memcmp(r.q + 38, "Casa", 4), "SCANU_RESULT_IND: baliza «Casa», canal 1, -40 dBm");
    }
    if (aic_conexao(p, &c)) {
        conexoes++;
        CHECK(c.estado == 0 && c.ap_idx == 5 && c.aid == 7 && c.vif == 2 && c.qos && c.freq == 2437 && c.bssid[5] == 6,
              "SM_CONNECT_IND: asociado, AP en la estación 5, AID 7");
    }
}

/* D515: reinicio en caliente: un 8d81 cuyo firmware no contesta al primer mensaje se manda a la ROM (REBOOT) */
static void prueba_reinicio(void)
{
    qresp = 0;
    memset(pedidos, 0, sizeof pedidos);
    novo_aic();
    aic_fmac_t f;
    sem_resposta_a = AIC_MM_SET_STACK_START_REQ;
    int r = aic_fmac_iniciar(&a, &f);
    sem_resposta_a = -1;
    CHECK(r < 0 && !strcmp(a.passo, "MM_SET_STACK_START"), "el FullMAC no contesta al primer mensaje: el arranque falla");
    tipo_app = 0; inicio_app = 0;
    CHECK(aic_reiniciar(&a) == 0 && pedidos[AIC_DBG_START_APP_REQ] == 1 && tipo_app == AIC_START_APP_REBOOT && tam_pedido[AIC_DBG_START_APP_REQ] == 8,
          "aic_reiniciar manda DBG_START_APP de tipo REBOOT (8 bytes)");
}

static void prueba_fmac(void)
{
    qresp = 0;
    memset(pedidos, 0, sizeof pedidos);
    novo_aic();
    aic_fmac_t f;
    int r = aic_fmac_iniciar(&a, &f);
    CHECK(r == 0, "arranque FullMAC (%s%s%s)", a.passo, r ? ": " : "", r ? a.motivo : "");
    CHECK(f.mac[0] == 0x88 && f.mac[5] == 0x99 && f.vif == 2 && !strcmp(f.fw, "sim 6.9.1.1") && f.versao_lmac == 0x0A0B0C0D &&
          f.tem_5g && f.max_sta == 32 && f.calib[0] == 0x11110000, "MAC, interfaz, versiones y calibración");
    CHECK(tam_pedido[AIC_ME_CONFIG_REQ] == AIC_SZ_ME_CONFIG && tam_pedido[AIC_ME_CHAN_CONFIG_REQ] == AIC_SZ_ME_CHAN_CONFIG &&
          tam_pedido[AIC_MM_START_REQ] == AIC_SZ_MM_START && tam_pedido[AIC_MM_ADD_IF_REQ] == AIC_SZ_MM_ADD_IF &&
          tam_pedido[AIC_MM_SET_RF_CALIB_REQ] == AIC_SZ_MM_RF_CALIB && tam_pedido[AIC_MM_SET_TXPWR_IDX_LVL_REQ] == AIC_SZ_TXPWR_LVL,
          "tamaños de los mensajes = sizeof del driver de Linux");
    static const uint16_t orden[] = { AIC_MM_SET_STACK_START_REQ, AIC_MM_GET_FW_VERSION_REQ, AIC_MM_SET_TXPWR_IDX_LVL_REQ,
                                      AIC_MM_SET_RF_CALIB_REQ, AIC_MM_GET_MAC_ADDR_REQ, AIC_MM_RESET_REQ, AIC_MM_VERSION_REQ,
                                      AIC_ME_CONFIG_REQ, AIC_ME_CHAN_CONFIG_REQ, AIC_MM_START_REQ, AIC_MM_ADD_IF_REQ };
    bool todos = true;
    for (unsigned i = 0; i < sizeof orden / sizeof orden[0]; i++) if (pedidos[orden[i]] != 1) todos = false;
    CHECK(todos, "cada mensaje del arranque una vez");
    /* Búsqueda */
    static uint8_t par[AIC_SZ_SM_CONNECT > AIC_SZ_SCANU_START ? AIC_SZ_SM_CONNECT : AIC_SZ_SCANU_START];
    uint8_t cfm[4] = { 0 };
    aic_montar_busca(par, f.vif, (const uint8_t *)"", 0);
    ind_vistas = resultados_vistos = 0;
    r = aic_pedido_ind(&a, AIC_SCANU_START_REQ, AIC_TASK_SCANU, par, AIC_SZ_SCANU_START, AIC_SCANU_START_CFM, cfm, 3, ver_ind, 0, 5000);
    CHECK(r == 3 && cfm[2] == 3 && resultados_vistos == 3, "búsqueda: 3 resultados por indicación y SCANU_START_CFM");
    CHECK(aic_l16(ultimo_scan) == 2412 && aic_l16(ultimo_scan + 6 * 12) == 2472 && ultimo_scan[367] == 13 && ultimo_scan[368] == 1 &&
          ultimo_scan[366] == 2 && ultimo_scan[352] == 0xFF, "SCANU_START_REQ: canales 1-13, un SSID comodín, difusión");
    /* Conexión WPA2 con un RSN */
    static const uint8_t rsn[22] = { 0x30, 20, 1, 0, 0, 0x0F, 0xAC, 4, 1, 0, 0, 0x0F, 0xAC, 4, 1, 0, 0, 0x0F, 0xAC, 2, 0, 0 };
    uint8_t bssid[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 6 };
    aic_montar_conexao(par, f.vif, (const uint8_t *)"Casa", 4, bssid, 2437, true, rsn, sizeof rsn);
    conexoes = 0;
    r = aic_pedido_ind(&a, AIC_SM_CONNECT_REQ, AIC_TASK_SM, par, AIC_SZ_SM_CONNECT, AIC_SM_CONNECT_CFM, cfm, 1, ver_ind, 0, 5000);
    /* la IND llega detrás de la CFM: se recoge en la siguiente lectura */
    uint8_t b[2200];
    int n = sim_receber(0, b, sizeof b, 10);
    uint32_t pos = 0;
    aic_pacote_t p;
    while (n > 0 && aic_rx_proximo(b, (uint32_t)n, &pos, &p) == 1) ver_ind(0, &p);
    CHECK(r == 1 && cfm[0] == 0 && conexoes == 1, "SM_CONNECT: confirmación e indicación");
    CHECK(ultimo_connect[0] == 4 && !memcmp(ultimo_connect + 1, "Casa", 4) && ultimo_connect[39] == 6 && aic_l16(ultimo_connect + 40) == 2437 &&
          aic_l32(ultimo_connect + 48) == (AIC_CONTROL_PORT_HOST | AIC_WPA_WPA2_IN_USE) && ultimo_connect[52] == 0x88 &&
          ultimo_connect[53] == 0x8E && aic_l16(ultimo_connect + 54) == sizeof rsn && ultimo_connect[61] == 2 &&
          !memcmp(ultimo_connect + 64, rsn, sizeof rsn), "SM_CONNECT_REQ: SSID, BSSID, canal 6, WPA2 con el puerto en el sistema, RSN");
    aic_montar_conexao(par, f.vif, (const uint8_t *)"Abierta", 7, bssid, 2412, false, (const uint8_t *)0, 0);
    CHECK(aic_l32(par + 48) == 0 && aic_l16(par + 54) == 0, "red abierta: sin control de puerto ni IE");
    /* Claves */
    uint8_t k[32];
    for (int i = 0; i < 32; i++) k[i] = (uint8_t)(0xA0 + i);
    aic_montar_chave(par, 2, 5, 0, k, 16, AIC_CIFRA_CCMP, true);
    CHECK(par[0] == 0 && par[1] == 5 && par[4] == 16 && !memcmp(par + 8, k, 16) && par[40] == AIC_CIFRA_CCMP && par[41] == 2 && par[43] == 1,
          "MM_KEY_ADD_REQ de par (CCMP)");
    aic_montar_chave(par, 2, 5, 1, k, 32, AIC_CIFRA_TKIP, false);
    CHECK(par[0] == 1 && par[1] == 0xFF && par[4] == 32 && !memcmp(par + 8, k, 32) && par[40] == AIC_CIFRA_TKIP && par[43] == 0,
          "MM_KEY_ADD_REQ de grupo (TKIP, 32 bytes)");
}

static void prueba_dados(void)
{
    uint8_t eth[1514], b[2048];
    memset(eth, 0, sizeof eth);
    uint8_t da[6] = { 2, 0x11, 0x22, 0x33, 0x44, 6 }, sa[6] = { 0x88, 0, 0x33, 0x77, 0x10, 0x99 };
    memcpy(eth, da, 6); memcpy(eth + 6, sa, 6); eth[12] = 0x08; eth[13] = 0x00;
    for (int i = 14; i < 100; i++) eth[i] = (uint8_t)i;
    uint32_t n = aic_montar_dados(b, sizeof b, eth, 100, 2, 5, 0);
    CHECK(n == ((4 + 28 + 86 + 3) & ~3u) && (aic_l16(b) & 0xFFF) == n && b[2] == 1 && aic_l16(b + 4) == 86 &&
          !memcmp(b + 4 + 8, da, 6) && !memcmp(b + 4 + 14, sa, 6) && b[4 + 20] == 0x08 && b[4 + 21] == 0 && b[4 + 24] == 2 &&
          b[4 + 25] == 5 && !memcmp(b + 32, eth + 14, 86), "trama de datos: cabecera USB, hostdesc y cuerpo (%u bytes)", n);
    CHECK(aic_montar_dados(b, 50, eth, 100, 2, 5, 0) == 0 && aic_montar_dados(b, sizeof b, eth, 10, 2, 5, 0) == 0,
          "no cabe o demasiado corta: 0");
    /* Recepción: hw_rxhdr (60) + QoS data From DS con CCMP descifrado. */
    static uint8_t rx[2200];
    memset(rx, 0, sizeof rx);
    uint8_t *m = rx + 60;
    m[0] = 0x88; m[1] = 0x42;                       /* QoS data, From DS, protegida */
    memcpy(m + 4, sa, 6); memcpy(m + 10, da, 6); memcpy(m + 16, da, 6);
    uint32_t hl = 26 + 8;                           /* QoS + CCMP */
    uint8_t *llc = m + hl;
    llc[0] = 0xAA; llc[1] = 0xAA; llc[2] = 3; llc[6] = 0x88; llc[7] = 0x8E;
    for (int i = 0; i < 40; i++) llc[8 + i] = (uint8_t)(0x30 + i);
    uint32_t len = hl + 8 + 40;
    aic_p16(rx, (uint16_t)len);
    rx[2] = 0;                                       /* tipo de datos */
    rx[36] = 3 << 2;                                 /* decr_status = CCMP */
    rx[14] = (uint8_t)(int8_t)-55;
    uint32_t pos = 0;
    aic_pacote_t p;
    int r = aic_rx_proximo(rx, 60 + len + 8, &pos, &p);
    static uint8_t out[1600];
    int rssi = 0;
    bool eapol = false;
    uint32_t ne = r == 1 ? aic_rx_eth(&p, out, sizeof out, &rssi, &eapol) : 0;
    CHECK(r == 1 && p.tipo == AIC_USB_DADOS && pos == ((60 + len + 3) & ~3u) && ne == 14 + 40 && !memcmp(out, sa, 6) &&
          !memcmp(out + 6, da, 6) && out[12] == 0x88 && out[13] == 0x8E && out[14] == 0x30 && eapol && rssi == -55,
          "trama recibida (QoS, CCMP descifrado) a Ethernet: EAPOL, -55 dBm");
    /* Basura al azar: ni una lectura de más. */
    unsigned semente = 12345;
    for (int it = 0; it < 20000; it++) {
        uint32_t t = 1 + (semente % 2100);
        for (uint32_t i = 0; i < t; i++) { semente = semente * 1103515245u + 12345u; rx[i] = (uint8_t)(semente >> 16); }
        if (it & 1) { rx[0] = (uint8_t)t; rx[1] = (uint8_t)(t >> 8); rx[2] = it & 2 ? 0x11 : 0; }
        uint8_t *dyn = malloc(t);
        memcpy(dyn, rx, t);
        pos = 0;
        int guard = 0;
        while (aic_rx_proximo(dyn, t, &pos, &p) == 1 && guard++ < 1000) {
            (void)aic_rx_eth(&p, out, sizeof out, &rssi, &eapol);
            aic_resultado_t rr; aic_conexao_t cc;
            (void)aic_resultado(&p, &rr); (void)aic_conexao(&p, &cc);
        }
        free(dyn);
    }
    oks++;
    printf("ok 20000 transferencias de basura sin leer de más (ASan)\n");
}

int main(int argc, char **argv)
{
    montar_tabla();
    prueba_formatos();
    prueba_tabla(tabla_sint, ntabla_sint, false);
    prueba_carga(false);
    prueba_reinicio();
    prueba_fmac();
    prueba_dados();
    if (argc > 1) {
        dir_real = argv[1];
        uint8_t *d; uint32_t n;
        if (sim_ler(0, "fw_patch_table_8800d80_u02.bin", &d, &n) == 0) {
            prueba_tabla(d, n, true);
            free(d);
            prueba_carga(true);
        } else printf("aviso: sin firmware real en %s\n", dir_real);
    }
    printf("%d comprobaciones, %d fallos\n", oks + fallos, fallos);
    if (!fallos) printf("aic8800 ok\n");
    return fallos ? 1 : 0;
}
