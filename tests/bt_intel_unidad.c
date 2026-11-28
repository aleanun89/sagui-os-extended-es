// SPDX-License-Identifier: GPL-2.0-or-later
/* bt_intel_unidad.c - pruebas en el PC del firmware de los Bluetooth Intel y de los varios controladores (D516):
 * versión clásica y TLV, nombres de fichero (y el alternativo), cabeceras .sfi, troceado del «secure send», DDC,
 * la carga entera contra un cargador de arranque Intel simulado, y la lista de controladores con dos adaptadores
 * simulados (el Intel 8087:0026 del portátil y el del pincho AIC8800 a69c:8d81).
 * Se compila con -DBT_ANFITRION y las fuentes de kernel/bluetooth/. Sale con 0 si todo bien. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../kernel/bluetooth/bt_intel.h"
#include "../kernel/bluetooth/bt_adapt.h"

static int fallos, pruebas;
#define CHECA(c, ...) do { pruebas++; if (!(c)) { fallos++; printf("FALLA (l.%d): ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ------------------------------------------------------------------ un .sfi sintético */

static uint8_t sfi[8192];
static int nsfi, nbuf_ordens;

static void le32p(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

/* Cabecera (RSA o RSA+ECDSA) y un búfer de órdenes de tamaños variados, con la 0xFC0E (boot_param) en medio. */
static void sfi_fazer(bool ecdsa)
{
    memset(sfi, 0, sizeof sfi);
    for (int i = 0; i < 644; i++) sfi[i] = (uint8_t)(i * 7);
    le32p(sfi + 8, 0x00010000);
    int k = 644;
    if (ecdsa) {
        for (int i = 0; i < 320; i++) sfi[644 + i] = (uint8_t)(i * 3);
        sfi[644] = 0x06;
        le32p(sfi + 652, 0x00020000);
        k = 964;
    }
    int ini = k;
    for (int c = 0; c < 40; c++) {
        int len = (c * 37) % 120 + 1;
        uint16_t op = c == 17 ? 0xfc0e : 0xfc8e;
        sfi[k] = (uint8_t)op; sfi[k + 1] = (uint8_t)(op >> 8); sfi[k + 2] = (uint8_t)len;
        for (int i = 0; i < len; i++) sfi[k + 3 + i] = (uint8_t)(c + i);
        if (c == 17) { sfi[k + 2] = 4; le32p(sfi + k + 3, 0x00012800); len = 4; }
        k += 3 + len;
    }
    /* los .sfi reales cuadran a 4 bytes: una última orden de relleno para que todo se mande */
    int len = 1;
    while ((k - ini + 3 + len) % 4) len++;
    sfi[k] = 0x8e; sfi[k + 1] = 0xfc; sfi[k + 2] = (uint8_t)len;
    k += 3 + len;
    nsfi = k;
    nbuf_ordens = k - ini;
}

/* ------------------------------------------------------------------ cargador Intel simulado */

static struct {
    bool operativo, tlv, falta_exacto;
    int frag, bytes_ordens, bytes_esperados, ddc_regs;
    uint32_t boot_param_reset;
    uint8_t fila[64][64];
    int fila_n[64], fc, ff;
    char pedidos[8][48];
    int npedidos;
    uint32_t agora;
} sim;

static void enc(const uint8_t *ev, int n) { memcpy(sim.fila[sim.ff % 64], ev, (size_t)n); sim.fila_n[sim.ff % 64] = n; sim.ff++; }

static void completo(uint16_t op, const uint8_t *ret, int n)
{
    uint8_t ev[64] = { 0x0e, (uint8_t)(3 + n), 1, (uint8_t)op, (uint8_t)(op >> 8) };
    memcpy(ev + 5, ret, (size_t)n);
    enc(ev, 5 + n);
}

static void versao_responder(void)
{
    if (sim.tlv) {
        uint8_t r[40];
        int k = 0;
        r[k++] = 0;
        r[k++] = 0x10; r[k++] = 4; le32p(r + k, 0x00000410); k += 4;          /* cnvi_top -> 0041 */
        r[k++] = 0x11; r[k++] = 4; le32p(r + k, 0x00000410); k += 4;          /* cnvr_top -> 0041 */
        r[k++] = 0x12; r[k++] = 4; le32p(r + k, 0x00193700); k += 4;          /* cnvi_bt: plataforma 37, variante 0x19 */
        r[k++] = 0x1c; r[k++] = 1; r[k++] = sim.operativo ? 3 : 1;           /* imagen */
        r[k++] = 0x2f; r[k++] = 1; r[k++] = 1;                               /* sbe ECDSA */
        r[k++] = 0x99; r[k++] = 2; r[k++] = 0; r[k++] = 0;                   /* uno desconocido */
        completo(0xfc05, r, k);
    } else {
        uint8_t r[10] = { 0, 0x37, 0x13, 0x20, (uint8_t)(sim.operativo ? 0x23 : 0x06), 0x01, 0x10, 0x25, 0x19, 0 };
        completo(0xfc05, r, 10);
    }
}

static int s_cmd(const uint8_t *p, int n)
{
    uint16_t op = bt_le16(p);
    (void)n;
    if (op == 0xfc05) versao_responder();
    else if (op == 0xfc0d) { uint8_t r[23] = { 0 }; r[4] = 0x18; completo(op, r, 23); }
    else if (op == 0xfc01) {
        sim.boot_param_reset = (uint32_t)p[7] | (uint32_t)p[8] << 8 | (uint32_t)p[9] << 16 | (uint32_t)p[10] << 24;
        sim.operativo = true;
        uint8_t ev[4] = { 0xff, 2, 0x02, 0 };
        enc(ev, 4);
    } else if (op == 0xfc8b) { sim.ddc_regs++; uint8_t r = 0; completo(op, &r, 1); }
    else if (op == 0xfc52) { uint8_t r = 0; completo(op, &r, 1); }
    return 0;
}

static int s_bulk(const void *d, int n)
{
    const uint8_t *p = d;
    if (bt_le16(p) != 0xfc09 || p[2] != n - 3) return -1;
    sim.frag++;
    if (p[3] == 1) sim.bytes_ordens += n - 4;
    uint8_t r = 0;
    completo(0xfc09, &r, 1);
    if (sim.bytes_ordens == sim.bytes_esperados && p[3] == 1) { uint8_t ev[3] = { 0xff, 1, 0x06 }; enc(ev, 3); }
    return n;
}

static int s_evento(uint8_t *ev, int max, uint32_t ms)
{
    if (sim.fc == sim.ff) { sim.agora += ms; return 0; }
    int n = sim.fila_n[sim.fc % 64];
    memcpy(ev, sim.fila[sim.fc % 64], (size_t)(n < max ? n : max));
    sim.fc++;
    return n;
}

static uint8_t ddc[64] = { 4, 0x01, 0x02, 0xaa, 0xbb, 6, 0x03, 0x04, 1, 2, 3, 4 };
static int s_firmware(const char *nome, const uint8_t **d, int *n)
{
    if (sim.npedidos < 8) snprintf(sim.pedidos[sim.npedidos++], 48, "%s", nome);
    const char *ext = strrchr(nome, '.');
    if (sim.falta_exacto && strcmp(nome, "intel/ibt-19-32-1.sfi") == 0) return -1;
    if (strcmp(ext, ".ddc") == 0) { *d = ddc; *n = 12; return 0; }
    if (strstr(nome, "ibt-19-0-4") || strstr(nome, "ibt-19-32-1") || strstr(nome, "ibt-0041-0041")) { *d = sfi; *n = nsfi; return 0; }
    return -1;
}
static void s_liberar(const uint8_t *d) { (void)d; }
static uint32_t s_ms(void) { return sim.agora++; }
static void s_reg(const char *t) { (void)t; }

static bt_plat_t plat = { .enviar_cmd = s_cmd, .ms = s_ms, .registro = s_reg, .firmware = s_firmware, .firmware_liberar = s_liberar,
                          .usb_bulk_salida = s_bulk, .evento_esperar = s_evento, .usb_vid = 0x8087, .usb_pid = 0x0026 };

static int esperados(int ini, uint8_t sbe)
{
    bt_intel_frag_t f;
    bt_intel_frag_iniciar(&f, sfi, nsfi, ini, sbe);
    uint8_t t; const uint8_t *p; int l, tot = 0;
    while (bt_intel_frag_seguinte(&f, &t, &p, &l) > 0) if (t == 1) tot += l;
    return tot;
}

int main(void)
{
    /* ------------------------------------------------ identificación */
    CHECA(bt_intel_eh(0x8087, 0x0026) && bt_intel_eh(0x8087, 0x0032), "AX201 y AX210 son Intel con firmware");
    CHECA(!bt_intel_eh(0xa69c, 0x8d81) && !bt_intel_eh(0x0a12, 0x0001) && !bt_intel_eh(0x8087, 0x07dc), "AIC8800, CSR8510 y el 7260 (otro método) no");

    bt_intel_ver_t v;
    uint8_t clas[10] = { 0, 0x37, 0x13, 0x00, 0x06, 0x04, 1, 2, 3, 0 };
    CHECA(bt_intel_versao(clas, 10, &v) == 0 && !v.tlv && v.hw_variant == 0x13 && v.cargador && !v.operativo, "versión clásica en el cargador");
    char nome[48];
    CHECA(bt_intel_nome(&v, NULL, "sfi", 0, nome, sizeof nome) == 0 && strcmp(nome, "intel/ibt-19-0-4.sfi") == 0, "nombre clásico: %s", nome);
    clas[3] = 32; clas[5] = 1;
    bt_intel_versao(clas, 10, &v);
    CHECA(bt_intel_nome(&v, NULL, "ddc", 0, nome, sizeof nome) == 0 && strcmp(nome, "intel/ibt-19-32-1.ddc") == 0, "nombre con revisiones: %s", nome);
    CHECA(bt_intel_nome(&v, NULL, "sfi", 1, nome, sizeof nome) == 0 && strcmp(nome, "intel/ibt-19-0-4.sfi") == 0, "alternativo de la familia 19: %s", nome);
    clas[4] = 0x23;
    CHECA(bt_intel_versao(clas, 10, &v) == 0 && v.operativo, "versión clásica ya operativa");
    clas[0] = 1;
    CHECA(bt_intel_versao(clas, 10, &v) < 0, "estado distinto de 0: no se entiende");
    sim.tlv = true;
    sim.ff = sim.fc = 0;
    versao_responder();
    uint8_t ev[64];
    int n = s_evento(ev, 64, 0);
    CHECA(bt_intel_versao(ev + 5, n - 5, &v) == 0 && v.tlv && v.hw_variant == 0x19 && v.cargador && v.sbe_type == 1, "versión TLV (AX210) en el cargador, ECDSA");
    CHECA(bt_intel_nome(&v, NULL, "sfi", 0, nome, sizeof nome) == 0 && strcmp(nome, "intel/ibt-0041-0041.sfi") == 0, "nombre TLV: %s", nome);
    uint8_t mala[6] = { 0, 0x10, 9, 1, 2, 3 };
    CHECA(bt_intel_versao(mala, 6, &v) < 0, "TLV que se sale: no se entiende");

    /* ------------------------------------------------ cabeceras y troceado */
    sfi_fazer(false);
    CHECA(bt_intel_sfi(sfi, nsfi, 0x13, 0) == 644, "RSA: las órdenes empiezan en 644");
    CHECA(bt_intel_sfi(sfi, nsfi, 0x13, 1) < 0 && bt_intel_sfi(sfi, nsfi, 0x19, 0) < 0, "RSA con ECDSA pedido o variante nueva sin ECDSA: no");
    bt_intel_frag_t f;
    bt_intel_frag_iniciar(&f, sfi, nsfi, 644, 0);
    uint8_t t; const uint8_t *p; int l, k = 0, cab = 0, tot = 0, malos = 0;
    static const uint8_t tipos_rsa[] = { 0, 3, 3, 2, 2 };
    const uint8_t *esperado = sfi + 644;
    int r;
    while ((r = bt_intel_frag_seguinte(&f, &t, &p, &l)) > 0) {
        if (t != 1) { if (k >= 5 || t != tipos_rsa[k] || l != 128) malos++; k++; cab++; continue; }
        if (p != esperado || l > 252 || (l != 252 && l % 4)) malos++;
        esperado += l;
        tot += l;
    }
    CHECA(r == 0 && cab == 5 && malos == 0, "RSA: 5 trozos de cabecera (CSS, clave x2, firma x2) y órdenes en trozos de 252 o múltiplos de 4 (%d malos)", malos);
    CHECA(f.tem_boot_param && f.boot_param == 0x00012800, "boot_param de la orden 0xFC0E: %08x", f.boot_param);
    CHECA(tot == nbuf_ordens, "se manda el búfer de órdenes entero, en orden (%d de %d)", tot, nbuf_ordens);
    sfi_fazer(true);
    CHECA(bt_intel_sfi(sfi, nsfi, 0x19, 1) == 964, "ECDSA: las órdenes empiezan en 964");
    bt_intel_frag_iniciar(&f, sfi, nsfi, 964, 1);
    bt_intel_frag_seguinte(&f, &t, &p, &l);
    CHECA(t == 0 && l == 128 && p == sfi + 644, "ECDSA: el CSS sale de 644");
    bt_intel_frag_seguinte(&f, &t, &p, &l);
    CHECA(t == 3 && l == 96, "ECDSA: clave pública de 96");
    bt_intel_frag_seguinte(&f, &t, &p, &l);
    CHECA(t == 2 && l == 96 && p == sfi + 644 + 128 + 96, "ECDSA: firma de 96");
    uint8_t roto[700];
    memcpy(roto, sfi, 700);
    roto[646] = 200;   /* primera orden: longitud que se sale */
    bt_intel_frag_iniciar(&f, roto, 700, 644, 0);
    while ((r = bt_intel_frag_seguinte(&f, &t, &p, &l)) > 0) ;
    CHECA(r < 0, "búfer de órdenes roto: error");

    int pos = 0, regs = 0;
    while ((r = bt_intel_ddc_seguinte(ddc, 12, &pos, &p, &l)) > 0) regs++;
    CHECA(r == 0 && regs == 2, "DDC: 2 registros (longitud + 1 bytes cada uno)");
    uint8_t ddc_mal[4] = { 9, 1, 2, 3 };
    pos = 0;
    CHECA(bt_intel_ddc_seguinte(ddc_mal, 4, &pos, &p, &l) < 0, "DDC que se sale: corrupto");

    /* ------------------------------------------------ carga entera: AX201 (clásica) contra el simulado */
    sfi_fazer(false);
    memset(&sim, 0, sizeof sim);
    sim.falta_exacto = true;   /* ibt-19-32-1 no está: se usa ibt-19-0-4 */
    sim.bytes_esperados = esperados(644, 0);
    r = bt_intel_cargar(&plat);
    CHECA(r == 1 && sim.operativo, "AX201: firmware cargado y operativo (%d: %s)", r, bt_intel_estado());
    CHECA(sim.boot_param_reset == 0x00012800, "Intel_Reset con el boot_param del fichero (%08x)", sim.boot_param_reset);
    CHECA(sim.ddc_regs == 2, "DDC aplicado (%d registros)", sim.ddc_regs);
    CHECA(sim.npedidos >= 2 && strcmp(sim.pedidos[0], "intel/ibt-19-32-1.sfi") == 0 && strcmp(sim.pedidos[1], "intel/ibt-19-0-4.sfi") == 0,
          "pide ibt-19-32-1 y, como falta, ibt-19-0-4");
    r = bt_intel_cargar(&plat);
    CHECA(r == 0, "ya operativo: no se carga nada");
    /* AX210 (TLV, ECDSA) */
    sfi_fazer(true);
    memset(&sim, 0, sizeof sim);
    sim.tlv = true;
    sim.bytes_esperados = esperados(964, 1);
    plat.usb_pid = 0x0032;
    r = bt_intel_cargar(&plat);
    CHECA(r == 1 && strcmp(sim.pedidos[0], "intel/ibt-0041-0041.sfi") == 0, "AX210: ibt-0041-0041 cargado (%d: %s)", r, bt_intel_estado());
    /* sin firmware */
    memset(&sim, 0, sizeof sim);
    plat.usb_pid = 0x0026;
    plat.firmware = NULL;
    r = bt_intel_cargar(&plat);
    CHECA(r < 0, "sin la función de firmware: fallo y no se manda nada");
    plat.firmware = s_firmware;
    memset(&sim, 0, sizeof sim);
    nsfi = 100;   /* demasiado corto */
    r = bt_intel_cargar(&plat);
    CHECA(r < 0 && sim.frag == 0, "un .sfi que no cuadra no se manda: %s", bt_intel_estado());
    /* un no-Intel: ni se le habla */
    memset(&sim, 0, sizeof sim);
    plat.usb_vid = 0xa69c; plat.usb_pid = 0x8d81;
    CHECA(bt_intel_cargar(&plat) == 0 && sim.ff == 0, "AIC8800: el cargador Intel ni le habla");

    /* ------------------------------------------------ dos controladores a la vez */
    bt_ads_t a;
    bt_ad_iniciar(&a);
    int intel_usb = 1, aic_usb = 2, csr_usb = 3;
    int i0 = bt_ad_juntar(&a, &intel_usb, 0x8087, 0x0026, false, "Intel AX201");
    int i1 = bt_ad_juntar(&a, &aic_usb, 0xa69c, 0x8d81, true, "AIC8800");
    CHECA(i0 == 0 && i1 == 1, "dos controladores: hci0 y hci1");
    CHECA(bt_ad_juntar(&a, &intel_usb, 0x8087, 0x0026, false, "Intel AX201") == -1, "el mismo dispositivo no se registra dos veces");
    CHECA(bt_ad_proximo(&a) == 0, "el primero en llegar se activa");
    bt_ad_ativar(&a, 0);
    CHECA(a.ativo == 0 && a.v[0].estado == BTAD_ATIVO && a.v[1].estado == BTAD_ESPERA && bt_ad_proximo(&a) == -1, "uno activo, el otro espera");
    CHECA(bt_intel_eh(a.v[0].vid, a.v[0].pid) && !bt_intel_eh(a.v[1].vid, a.v[1].pid), "el firmware Intel solo es del hci0");
    bt_ad_falhou(&a, "Intel: falta el firmware intel/ibt-19-0-4.sfi");
    CHECA(a.ativo == -1 && a.v[0].estado == BTAD_FALHOU && strstr(a.v[0].motivo, "falta"), "el Intel falla y queda marcado con el motivo");
    CHECA(bt_ad_proximo(&a) == 1, "se pasa al AIC8800");
    bt_ad_ativar(&a, 1);
    CHECA(a.ativo == 1 && a.v[1].estado == BTAD_ATIVO && a.v[0].estado == BTAD_FALHOU, "el AIC8800 es el activo; el Intel sigue en «falló»");
    CHECA(bt_ad_escolher(&a, 1) == 1 && bt_ad_escolher(&a, 3) < 0, "elegir el activo no cambia nada; uno que no existe, error");
    CHECA(bt_ad_escolher(&a, 0) == 0, "la persona pide el Intel otra vez");
    bt_ad_ativar(&a, 0);
    CHECA(a.ativo == 0 && a.v[0].estado == BTAD_ATIVO && a.v[1].estado == BTAD_ESPERA && a.v[0].motivo[0] == 0, "el Intel activo, el AIC8800 espera");
    int i2 = bt_ad_juntar(&a, &csr_usb, 0x0a12, 0x0001, false, "CSR8510");
    CHECA(i2 == 2 && a.ativo == 0, "un CSR8510 enchufado después espera (hci2)");
    CHECA(bt_ad_retirar(&a, &intel_usb) && a.ativo == -1 && a.v[0].estado == BTAD_LIVRE, "se retira el activo: hueco libre");
    CHECA(bt_ad_proximo(&a) == 1, "le toca al siguiente por número (hci1)");
    bt_ad_ativar(&a, 1);
    CHECA(!bt_ad_retirar(&a, &csr_usb) && a.ativo == 1, "retirar uno que espera no toca el activo");
    int i3 = bt_ad_juntar(&a, &intel_usb, 0x8087, 0x0026, false, "Intel AX201");
    CHECA(i3 == 0, "el Intel vuelve y ocupa el hueco libre (hci0)");
    int x1 = 9, x2 = 10, x3 = 11;
    bt_ad_juntar(&a, &x1, 1, 1, false, "x");
    bt_ad_juntar(&a, &x2, 1, 1, false, "x");
    CHECA(bt_ad_juntar(&a, &x3, 1, 1, false, "x") == -2 && bt_ad_contar(&a) == BT_MAX_ADAPT, "lista llena: el quinto no entra");

    /* ------------------------------------------------ los .sfi de verdad, si están (input_share, no van en git) */
    static const struct { const char *ruta; uint8_t var, sbe; int ini; } reais[] = {
        { "input_share/firmware/intel/ibt-19-0-4.sfi", 0x13, 0, 644 }, { "input_share/firmware/intel/ibt-0041-0041.sfi", 0x19, 1, 964 } };
    for (int q = 0; q < 2; q++) {
        FILE *fp = fopen(reais[q].ruta, "rb");
        if (!fp) { printf("VAL sin %s (se salta)\n", reais[q].ruta); continue; }
        static uint8_t big[2 << 20];
        int nb = (int)fread(big, 1, sizeof big, fp);
        fclose(fp);
        int ini = bt_intel_sfi(big, nb, reais[q].var, reais[q].sbe);
        bt_intel_frag_iniciar(&f, big, nb, ini < 0 ? 0 : ini, reais[q].sbe);
        int nf = 0, tb = 0;
        while ((r = bt_intel_frag_seguinte(&f, &t, &p, &l)) > 0) { nf++; if (t == 1) tb += l; }
        CHECA(ini == reais[q].ini && r == 0 && tb == nb - ini && f.tem_boot_param, "%s de verdad: cabecera, %d fragmentos, todo el búfer (%d) y boot_param %08x",
              reais[q].ruta, nf, tb, f.boot_param);
    }

    printf("%d pruebas, %d fallos\n", pruebas, fallos);
    if (!fallos) printf("TUDO OK\n");
    return fallos ? 1 : 0;
}
