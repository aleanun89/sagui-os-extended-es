// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_sdma_unidad.c - prueba de unidad en el PC del 2D por el SDMA de las Radeon
 * GCN 1.1-1.2 (D608, h607): los paquetes del SDMA v2/v3 comparados campo a campo
 * con lo que emiten cik_sdma.c y sdma_v3_0.c de Linux 6.6, el análisis de la
 * cabecera del microcódigo (amdgpu_firmware_header) con los archivos de verdad de
 * firmware/amdgpu/ y con copias estropeadas, la detección por identificador PCI,
 * los controladores de pantalla de DCE 8/10/11 y un SDMA de software que lee el
 * anillo (con su relleno de NOP), decodifica y ejecuta COPY, CONSTANT_FILL, WRITE
 * y FENCE sobre una «VRAM» con direcciones de 40 bits, copiando dentro de cada
 * paquete en un orden cualquiera: los rectángulos tienen que dar lo mismo que la
 * CPU (memmove y relleno).
 *
 *   gcc -O2 -Wall -DR600_ANFITRION -I kernel/inc -o gcn_sdma_unidad tests/gcn_sdma_unidad.c \
 *       kernel/dispositivos/gcn_sdma.c kernel/dispositivos/gcn_dma.c kernel/dispositivos/r600_dma_pacotes.c
 *   ./gcn_sdma_unidad firmware/amdgpu
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gcn_sdma.h"
#include "r600_dma.h"
#include "acel_modo.h"

#define L        200
#define PASSO    208
#define A        120
#define ALTO     0xF4u              /* VRAM del MC en 0xF4_0000_0000, como la pone el VBE en muchas APU */
#define BASE_MC  0x00100000u
#define RASC_F   5
#define TOTAL    (PASSO * (A + 1 + RASC_F + 1))
#define RING_DW  1024               /* anillo pequeño: así da muchas vueltas */

static uint32_t vram[TOTAL], ref[PASSO * A];
static uint32_t anel[RING_DW];
static uint32_t wptr, rptr, valla;
static int falhas, verificacoes, modo_ordem, pacotes, janelas;
static uint32_t semente = 6071;
static uint32_t aleat(uint32_t n) { semente = semente * 1103515245u + 12345u; return (semente >> 8) % n; }

static void falha(const char *m)
{
    if (falhas < 12) printf("FALLO: %s\n", m);
    falhas++;
}
#define COMPROBAR(c, m) do { verificacoes++; if (!(c)) falha(m); } while (0)

/* Las macros de Linux 6.6 tal cual (cikd.h y tonga_sdma_pkt_open.h), para comparar con gcn_sdma.c. */
#define LX_SDMA_PACKET(op, sub_op, e) ((((e) & 0xFFFF) << 16) | (((sub_op) & 0xFF) << 8) | (((op) & 0xFF) << 0))
#define LX_HEADER_OP(x)     (((x) & 0xFF) << 0)
#define LX_HEADER_SUB_OP(x) (((x) & 0xFF) << 8)
#define LX_FILLSIZE(x)      (((x) & 0x3) << 30)

/* ------------------------------------------------------------ el SDMA de software */

static uint32_t *mem(uint32_t lo, uint32_t hi, uint32_t bytes)
{
    if (hi != ALTO) { falha("bits altos de la dirección (39:32)"); return NULL; }
    if (lo < BASE_MC || (lo & 3) || (uint64_t)(lo - BASE_MC) + bytes > (uint64_t)TOTAL * 4) { falha("fuera de la VRAM"); return NULL; }
    return vram + (lo - BASE_MC) / 4;
}

/* Ejecuta lo que hay entre rptr y wptr, como el F32: un paquete detrás de otro. */
static void sdma_executar(void)
{
    while (rptr != wptr) {
        uint32_t p[16];
        p[0] = anel[rptr];
        uint32_t op = p[0] & 0xFF, sub = (p[0] >> 8) & 0xFF, extra = p[0] >> 16;
        int n = op == SDMA_OP_NOP ? 1 : op == SDMA_OP_COPY ? (sub == SDMA_SUBOP_JANELA ? 13 : 7) : op == SDMA_OP_CONST_FILL ? 5
              : op == SDMA_OP_WRITE ? 5 : op == SDMA_OP_FENCE ? 4 : 0;
        if (!n) { falha("orden desconocida en el anillo"); rptr = wptr; return; }
        for (int i = 1; i < n; i++) p[i] = anel[(rptr + (uint32_t)i) & (RING_DW - 1)];
        rptr = (rptr + (uint32_t)n) & (RING_DW - 1);
        if (op == SDMA_OP_NOP) {
            if (p[0]) falha("NOP con bits");
            continue;
        }
        pacotes++;
        if (op == SDMA_OP_COPY && sub == SDMA_SUBOP_JANELA) {
            /* COPY_LINEAR_SUB_WINDOW de VI (GFX8), como lo lee el motor según radeonsi: tamaños menos 1. */
            janelas++;
            if ((p[0] >> 29) != 2 || (p[0] & 0x1FFF0000u)) { falha("subventana: 4 bytes por elemento y nada más"); continue; }
            uint32_t ox = p[3] & 0x3FFF, oy = (p[3] >> 16) & 0x3FFF, op_ = ((p[4] >> 16) & 0x3FFF) + 1;
            uint32_t dx = p[8] & 0x3FFF, dy = (p[8] >> 16) & 0x3FFF, dp = ((p[9] >> 16) & 0x3FFF) + 1;
            uint32_t w = (p[11] & 0x3FFF) + 1, h = ((p[11] >> 16) & 0x3FFF) + 1;
            if ((p[4] & 0xFFFF) || (p[9] & 0xFFFF) || p[12] || (p[3] & 0xC000C000u) || (p[8] & 0xC000C000u) || (p[11] & 0xC000C000u)) {
                falha("subventana: z = 0, profundidad 1 y campos de 14 bits");
                continue;
            }
            if (p[5] != ((op_ * 16384u - 1) & 0x0FFFFFFFu) || p[10] != ((dp * 16384u - 1) & 0x0FFFFFFFu)) { falha("subventana: pitch de capa"); continue; }
            if (ox + w > op_ || dx + w > dp) { falha("subventana: el rectángulo se sale del pitch"); continue; }
            uint32_t *o = mem(p[1], p[2], ((oy + h - 1) * op_ + ox + w) * 4), *d = mem(p[6], p[7], ((dy + h - 1) * dp + dx + w) * 4);
            if (!o || !d) continue;
            uint32_t *o0 = o + oy * op_ + ox, *d0 = d + dy * dp + dx;
            /* Origen y destino de un mismo paquete no pueden tocarse (el motor lee y escribe en cualquier orden). */
            bool toca = false;
            for (uint32_t j = 0; j < h && !toca; j++)
                for (uint32_t k = 0; k < h && !toca; k++) {
                    uint32_t *a0 = o0 + j * op_, *b0 = d0 + k * dp;
                    if (b0 < a0 + w && a0 < b0 + w) toca = true;
                }
            if (toca) falha("origen y destino de una subventana se tocan");
            uint32_t tot = w * h;
            for (uint32_t i = 0; i < tot; i++) {
                uint32_t k = modo_ordem == 0 ? i : modo_ordem == 1 ? tot - 1 - i : (i * 7919u) % tot;
                d0[(k / w) * dp + k % w] = o0[(k / w) * op_ + k % w];
            }
        } else if (op == SDMA_OP_COPY) {
            if (sub != SDMA_SUBOP_LINEAR || extra) { falha("COPY: sub-orden lineal sin extra"); continue; }
            if (p[2]) { falha("COPY: la palabra del cambio de orden de bytes va a 0"); continue; }
            uint32_t bytes = p[1];
            if (!bytes || bytes > SDMA_MAX_BYTES || (bytes & 3)) { falha("COPY: cuenta de bytes"); continue; }
            uint32_t *o = mem(p[3], p[4], bytes), *d = mem(p[5], p[6], bytes), w = bytes / 4;
            if (!o || !d) continue;
            if (d < o + w && o < d + w) falha("origen y destino de un paquete se tocan");
            switch (modo_ordem) {
            case 0: for (uint32_t i = 0; i < w; i++) d[i] = o[i]; break;
            case 1: for (uint32_t i = w; i-- > 0;) d[i] = o[i]; break;
            default: for (uint32_t i = 0; i < w; i++) { uint32_t k = (i * 7919u) % w; d[k] = o[k]; } break;
            }
        } else if (op == SDMA_OP_CONST_FILL) {
            if (sub || (p[0] >> 30) != 2 || (extra & 0x3FFF)) { falha("CONSTANT_FILL: FILLSIZE de palabras (2) y nada más"); continue; }
            uint32_t bytes = p[4];
            if (!bytes || bytes > SDMA_MAX_BYTES || (bytes & 3)) { falha("CONSTANT_FILL: cuenta de bytes"); continue; }
            uint32_t *d = mem(p[1], p[2], bytes);
            if (!d) continue;
            for (uint32_t i = 0; i < bytes / 4; i++) d[i] = p[3];
        } else if (op == SDMA_OP_WRITE) {
            if (sub || p[3] != 1) { falha("WRITE: lineal, una palabra"); continue; }
            uint32_t *d = mem(p[1], p[2], 4);
            if (d) *d = p[4];
        } else if (op == SDMA_OP_FENCE) {
            if (sub || extra) { falha("FENCE sin sub-orden"); continue; }
            if (p[1] != BASE_MC || p[2] != ALTO) { falha("FENCE: dirección"); continue; }
            valla = p[3];
        }
    }
}

static bool cabe(uint32_t n) { return ((rptr - wptr - 1) & (RING_DW - 1)) >= n + SDMA_ALINHA_DW; }

/* Como el driver: escribe en el anillo; si no cabe, el motor tiene que avanzar antes. */
static bool emitir_pacote(const uint32_t *p, int n)
{
    if (n <= 0) { falha("paquete vacío (0 = no vale)"); return false; }
    if (!cabe((uint32_t)n)) sdma_executar();
    for (int i = 0; i < n; i++) { anel[wptr] = p[i]; wptr = (wptr + 1) & (RING_DW - 1); }
    return true;
}

static void submeter(void)
{
    while (wptr & (SDMA_ALINHA_DW - 1)) { anel[wptr] = SDMA_NOP; wptr = (wptr + 1) & (RING_DW - 1); }
}

static uint32_t seq = 0x5D3A0000u;
static bool sim_barreira(void *ctx)
{
    (void)ctx;
    uint32_t p[8];
    seq++;
    if (!emitir_pacote(p, sdma_pkt_valla(p, ((uint64_t)ALTO << 32) | BASE_MC, seq))) return false;
    submeter();
    sdma_executar();
    if (valla != seq) { falha("la valla no llegó"); return false; }
    return true;
}

static bool sim_copia(void *ctx, uint32_t dst, uint32_t src, uint32_t ndw)
{
    (void)ctx;
    uint32_t p[8];
    return emitir_pacote(p, sdma_pkt_copiar(p, ((uint64_t)ALTO << 32) | dst, ((uint64_t)ALTO << 32) | src, ndw * 4));
}

static bool sim_encher(void *ctx, uint32_t dst, uint32_t bytes, uint32_t cor)
{
    (void)ctx;
    uint32_t p[8];
    return emitir_pacote(p, sdma_pkt_encher(p, ((uint64_t)ALTO << 32) | dst, cor, bytes));
}

/* La fila 0 de la VRAM es la página de control (la valla): la pantalla empieza en la fila 1. */
static const r600_geo_t geo = { BASE_MC + PASSO * 4, PASSO * 4, BASE_MC + PASSO * 4 * (A + 2), RASC_F };
static bool sim_janela(void *ctx, uint32_t dst, int dx, int dy, uint32_t src, int ox, int oy, int l, int a)
{
    (void)ctx;
    uint32_t p[16];
    return emitir_pacote(p, sdma_pkt_copiar_janela(p, false, ((uint64_t)ALTO << 32) | dst, dx, dy, PASSO,
                                                   ((uint64_t)ALTO << 32) | src, ox, oy, PASSO, l, a));
}

static const r600_saida_t saida = { NULL, sim_copia, sim_barreira };
static const gcn_saida_encher_t saida_e = { NULL, sim_encher };
static const gcn_saida_janela_t saida_j = { NULL, sim_janela, sim_barreira };
static bool por_janela;

static void fim_e_comparar(const char *que)
{
    submeter();
    sdma_executar();
    verificacoes++;
    if (memcmp(vram + PASSO, ref, sizeof ref)) falha(que);
}

static void copia(int ox, int oy, int dx, int dy, int l, int a)
{
    if (por_janela ? !gcn_copiar_ret_janela(&geo, &saida_j, ox, oy, dx, dy, l, a) : !r600_copiar_ret(&geo, &saida, ox, oy, dx, dy, l, a))
        falha(por_janela ? "gcn_copiar_ret_janela devolvió false" : "r600_copiar_ret devolvió false");
    if (dy > oy)
        for (int j = a - 1; j >= 0; j--) memmove(ref + (dy + j) * PASSO + dx, ref + (oy + j) * PASSO + ox, (size_t)l * 4);
    else
        for (int j = 0; j < a; j++) memmove(ref + (dy + j) * PASSO + dx, ref + (oy + j) * PASSO + ox, (size_t)l * 4);
    fim_e_comparar("la copia por el SDMA no da lo mismo que memmove");
}

static void enche(int x, int y, int l, int a, uint32_t cor)
{
    if (!gcn_preencher_ret(&geo, &saida_e, x, y, l, a, cor)) falha("gcn_preencher_ret devolvió false");
    for (int j = 0; j < a; j++)
        for (int i = 0; i < l; i++) ref[(y + j) * PASSO + x + i] = cor;
    fim_e_comparar("el relleno por el SDMA no da lo mismo que la CPU");
}

/* ------------------------------------------------------------ microcódigo */

static uint8_t *ler(const char *dir, const char *nome, uint32_t *n)
{
    char cam[512];
    snprintf(cam, sizeof cam, "%s/%s", dir, nome);
    FILE *f = fopen(cam, "rb");
    if (!f) { printf("FALLO: no se pudo abrir %s\n", cam); falhas++; return NULL; }
    static uint8_t buf[8][64 * 1024];
    static int k;
    uint8_t *b = buf[k++ & 7];
    *n = (uint32_t)fread(b, 1, sizeof buf[0], f);
    fclose(f);
    return b;
}

static void provar_firmware(const char *dir)
{
    static const struct { const char *nome; int ip; uint32_t versao, tam; } fs[] = {
        { "carrizo_sdma.bin", 3, 34, 10624 }, { "carrizo_sdma1.bin", 3, 34, 10624 }, { "stoney_sdma.bin", 3, 38, 10624 },
        { "tonga_sdma.bin", 3, 71, 10644 }, { "fiji_sdma.bin", 3, 34, 10644 }, { "bonaire_sdma.bin", 2, 76, 4456 },
        { "hawaii_sdma.bin", 2, 76, 4456 }, { "kaveri_sdma.bin", 2, 76, 4456 }, { "kabini_sdma.bin", 2, 76, 4456 },
        { "mullins_sdma.bin", 2, 76, 4456 },
    };
    char m[128], rel[64];
    for (unsigned i = 0; i < sizeof fs / sizeof fs[0]; i++) {
        uint32_t n = 0;
        uint8_t *b = ler(dir, fs[i].nome, &n);
        if (!b) continue;
        gcn_fw_t f;
        bool ok = gcn_fw_analisar(b, n, fs[i].ip, &f, m, sizeof m);
        snprintf(rel, sizeof rel, "amdgpu/%s", fs[i].nome);
        COMPROBAR(ok && n == fs[i].tam && f.versao == fs[i].versao && f.ip_maior == fs[i].ip && f.cab_maior == 1 &&
                  f.ucode_desloc == 256 && f.ucode_desloc + f.ucode_bytes <= n, "cabecera de un microcódigo de linux-firmware");
        if (!ok) printf("   %s: %s\n", fs[i].nome, m);
        COMPROBAR(gcn_fw_conhecido(rel, n, f.crc32), "tamaño y CRC-32 de los de linux-firmware 20241110");
        COMPROBAR(!gcn_fw_analisar(b, n, fs[i].ip == 2 ? 3 : 2, &f, m, sizeof m), "el de otro SDMA no vale");
    }
    /* Copias estropeadas del de Carrizo. */
    uint32_t n = 0;
    uint8_t *orig = ler(dir, "carrizo_sdma.bin", &n), *b = ler(dir, "carrizo_sdma.bin", &n);
    if (!orig || !b) return;
    gcn_fw_t f;
    COMPROBAR(gcn_fw_analisar(b, n, 3, &f, m, sizeof m) && f.crc32 == 0xC438A53Cu, "CRC-32 del de Carrizo (el de zlib)");
    COMPROBAR(!gcn_fw_analisar(b, n - 4, 3, &f, m, sizeof m), "archivo cortado: el tamaño de la cabecera no cuadra");
    COMPROBAR(!gcn_fw_analisar(b, 40, 3, &f, m, sizeof m), "archivo sin cabecera entera");
    COMPROBAR(!gcn_fw_analisar(NULL, 0, 3, &f, m, sizeof m), "sin archivo");
    memcpy(b, orig, n); b[8] = 2;                       /* cabecera 2.x */
    COMPROBAR(!gcn_fw_analisar(b, n, 3, &f, m, sizeof m), "cabecera que no es la 1.x");
    memcpy(b, orig, n); b[20] = 0x81; b[21] = 0x28; b[22] = 0; b[23] = 0;   /* 0x2881 bytes: no es de palabras */
    COMPROBAR(!gcn_fw_analisar(b, n, 3, &f, m, sizeof m), "microcódigo que no es de palabras enteras");
    memcpy(b, orig, n); b[24] = 0x00; b[25] = 0x02;     /* desde 512: se sale del archivo */
    COMPROBAR(!gcn_fw_analisar(b, n, 3, &f, m, sizeof m), "microcódigo fuera del archivo");
    memcpy(b, orig, n); b[24] = 0x10; b[25] = 0x00;     /* desde 16: dentro de la cabecera */
    COMPROBAR(!gcn_fw_analisar(b, n, 3, &f, m, sizeof m), "microcódigo encima de la cabecera");
    memcpy(b, orig, n); b[1000] ^= 1;                   /* un bit del código: la cabecera vale, el CRC no */
    COMPROBAR(gcn_fw_analisar(b, n, 3, &f, m, sizeof m) && !gcn_fw_conhecido("amdgpu/carrizo_sdma.bin", n, f.crc32),
              "un bit cambiado: no es el de linux-firmware");
    COMPROBAR(!gcn_fw_conhecido("amdgpu/otro_sdma.bin", n, 0xC438A53Cu), "uno que no está en la lista");
    static const uint8_t abc[] = "123456789";
    COMPROBAR(gcn_crc32(abc, 9) == 0xCBF43926u, "CRC-32 de «123456789» (el de la norma)");
}

/* ------------------------------------------------------------ main */

int main(int argc, char **argv)
{
    const char *dir_fw = argc > 1 ? argv[1] : "firmware/amdgpu";

    /* 1. Paquetes, campo a campo con las de Linux. */
    {
        uint32_t p[8], q[8];
        uint64_t d = 0xF412345600ull, s = 0xF40ABCDE40ull;
        /* sdma_v3_0_emit_copy_buffer / cik_sdma_emit_copy_buffer */
        q[0] = LX_HEADER_OP(1) | LX_HEADER_SUB_OP(0); q[1] = 4096; q[2] = 0;
        q[3] = (uint32_t)s; q[4] = (uint32_t)(s >> 32); q[5] = (uint32_t)d; q[6] = (uint32_t)(d >> 32);
        COMPROBAR(sdma_pkt_copiar(p, d, s, 4096) == 7 && !memcmp(p, q, 7 * 4), "COPY lineal: 7 palabras como sdma_v3_0_emit_copy_buffer");
        COMPROBAR((uint32_t)LX_SDMA_PACKET(1, 0, 0) == q[0], "la cabecera de CIK (SDMA_PACKET) es la misma que la de VI");
        COMPROBAR(sdma_pkt_copiar(p, d, s, 0) == 0 && sdma_pkt_copiar(p, d, s, SDMA_MAX_BYTES + 4) == 0, "COPY: 0 o demasiados bytes no valen");
        COMPROBAR(SDMA_MAX_BYTES <= 0x1FFFFFu && SDMA_MAX_BYTES <= 0x3FFFE0u && !(SDMA_MAX_BYTES & 31), "COPY: tope de CIK y de VI");
        /* sdma_v3_0_emit_fill_buffer, con FILLSIZE = 2 (palabras; cikd.h SDMA_CONSTANT_FILL_EXTRA_SIZE(2) = 0x8000) */
        q[0] = LX_HEADER_OP(11) | LX_FILLSIZE(2); q[1] = (uint32_t)d; q[2] = (uint32_t)(d >> 32); q[3] = 0x00A1B2C3u; q[4] = 256;
        COMPROBAR(sdma_pkt_encher(p, d, 0x00A1B2C3u, 256) == 5 && !memcmp(p, q, 5 * 4), "CONSTANT_FILL: 5 palabras de 32 bits");
        COMPROBAR((uint32_t)LX_SDMA_PACKET(11, 0, (2 << 14)) == q[0], "FILLSIZE en el extra de SDMA_PACKET (cikd.h)");
        COMPROBAR(sdma_pkt_encher(p, d, 0, 6) == 0 && sdma_pkt_encher(p, d + 2, 0, 8) == 0 && sdma_pkt_encher(p, d, 0, 0) == 0,
                  "CONSTANT_FILL: sin alinear o vacío no vale");
        /* sdma_v3_0_ring_test_ring */
        q[0] = LX_HEADER_OP(2) | LX_HEADER_SUB_OP(0); q[1] = (uint32_t)d; q[2] = (uint32_t)(d >> 32); q[3] = 1; q[4] = 0xDEADBEEFu;
        COMPROBAR(sdma_pkt_escrever(p, d, 0xDEADBEEFu) == 5 && !memcmp(p, q, 5 * 4), "WRITE lineal de una palabra");
        /* sdma_v3_0_ring_emit_fence (32 bits) */
        q[0] = LX_HEADER_OP(5); q[1] = (uint32_t)d; q[2] = (uint32_t)(d >> 32); q[3] = 0x1234u;
        COMPROBAR(sdma_pkt_valla(p, d, 0x1234u) == 4 && !memcmp(p, q, 4 * 4), "FENCE");
        COMPROBAR(SDMA_NOP == 0 && SDMA_ALINHA_DW == 16, "NOP = 0 y el anillo alineado a 16 palabras (align_mask 0xf)");
        /* COPY_LINEAR_SUB_WINDOW: lo que emite radeonsi (Mesa 25.2, si_sdma_copy_image.c) con bpp 4, z 0 y los x/y en
         * su campo; VI resta 1 al ancho y al alto, CIK no. */
        uint32_t r[13], j[13];
        r[0] = LX_SDMA_PACKET(1, 4, 0) | (2u << 29); r[1] = (uint32_t)s; r[2] = (uint32_t)(s >> 32); r[3] = 5 | 7u << 16;
        r[4] = (1408u - 1) << 16; r[5] = 1408u * 16384u - 1; r[6] = (uint32_t)d; r[7] = (uint32_t)(d >> 32); r[8] = 9 | 11u << 16;
        r[9] = (1408u - 1) << 16; r[10] = 1408u * 16384u - 1; r[11] = (1358u - 1) | (44u - 1) << 16; r[12] = 0;
        COMPROBAR(sdma_pkt_copiar_janela(j, false, d, 9, 11, 1408, s, 5, 7, 1408, 1358, 44) == 13 && !memcmp(j, r, sizeof r),
                  "COPY_LINEAR_SUB_WINDOW de VI: 13 palabras como radeonsi (GFX8)");
        r[11] = 1358u | 44u << 16;
        COMPROBAR(sdma_pkt_copiar_janela(j, true, d, 9, 11, 1408, s, 5, 7, 1408, 1358, 44) == 13 && !memcmp(j, r, sizeof r),
                  "COPY_LINEAR_SUB_WINDOW de CIK: ancho y alto sin restar 1 (GFX7)");
        COMPROBAR(!sdma_pkt_copiar_janela(j, false, d, 0, 0, 16384, s, 0, 0, 16384, 16384, 1) &&
                  !sdma_pkt_copiar_janela(j, false, d, 0, 16380, 1408, s, 0, 0, 1408, 10, 4) &&
                  !sdma_pkt_copiar_janela(j, false, d, 1400, 0, 1408, s, 0, 0, 1408, 10, 4) &&
                  !sdma_pkt_copiar_janela(j, false, d, 0, 0, 1408, s, 0, 0, 20000, 10, 4) &&
                  !sdma_pkt_copiar_janela(j, false, d + 2, 0, 0, 1408, s, 0, 0, 1408, 10, 4) &&
                  !sdma_pkt_copiar_janela(j, false, d, 0, 0, 1408, s, 0, 0, 1408, 0, 4),
                  "subventana: fuera de los campos de 14 bits, del pitch, sin alinear o vacía no vale");
    }

    /* 2. Familias y detección por identificador PCI. */
    {
        const gcn_sdma_familia_t *f = gcn_sdma_do_modelo(0x9874);   /* PRO A8-8600B (HP EliteBook 745 G3) */
        COMPROBAR(f && f->fam == GCN_FAM_CARRIZO && f->gen == GCN_GEN_VI && f->apu && f->dce == 11 && f->ip_sdma == 3 &&
                  f->dourado_cz && !strcmp(f->fw, "amdgpu/carrizo_sdma.bin"), "1002:9874 es Carrizo (APU, DCE 11, SDMA v3)");
        const gcn_modelo_t *m = gcn_modelo(0x9874);
        COMPROBAR(m && m->crtcs == 3 && !strcmp(m->nome, "Carrizo"), "Carrizo: 3 controladores (dce_v11_0.c)");
        f = gcn_sdma_do_modelo(0x98E4);
        COMPROBAR(f && f->fam == GCN_FAM_STONEY && f->apu && !f->dourado_cz && gcn_modelo(0x98E4)->crtcs == 2, "Stoney");
        f = gcn_sdma_do_modelo(0x130F);
        COMPROBAR(f && f->fam == GCN_FAM_KAVERI && f->gen == GCN_GEN_CIK && f->apu && f->dce == 8 && f->ip_sdma == 2 &&
                  gcn_modelo(0x130F)->crtcs == 4, "Kaveri (APU, DCE 8, SDMA v2, 4 controladores)");
        f = gcn_sdma_do_modelo(0x9830);
        COMPROBAR(f && f->fam == GCN_FAM_KABINI && gcn_modelo(0x9830)->crtcs == 2, "Kabini");
        f = gcn_sdma_do_modelo(0x985F);
        COMPROBAR(f && f->fam == GCN_FAM_MULLINS, "Mullins");
        f = gcn_sdma_do_modelo(0x6658);
        COMPROBAR(f && f->fam == GCN_FAM_BONAIRE && !f->apu && f->dce == 8 && gcn_modelo(0x6658)->crtcs == 6, "Bonaire (R7 260X)");
        f = gcn_sdma_do_modelo(0x67B1);
        COMPROBAR(f && f->fam == GCN_FAM_HAWAII && !f->apu, "Hawaii (R9 290/390)");
        f = gcn_sdma_do_modelo(0x6939);
        COMPROBAR(f && f->fam == GCN_FAM_TONGA && f->dce == 10 && !f->apu, "Tonga (R9 285/380)");
        f = gcn_sdma_do_modelo(0x7300);
        COMPROBAR(f && f->fam == GCN_FAM_FIJI && f->dce == 10, "Fiji");
        COMPROBAR(!gcn_sdma_do_modelo(0x67DF) && !gcn_sdma_do_modelo(0x694C) && !gcn_sdma_do_modelo(0x687F), "Polaris, Vega M y Vega: no (v11)");
        COMPROBAR(!gcn_sdma_do_modelo(0x6818) && !gcn_sdma_do_modelo(0x6611), "las SI no van por el SDMA (D360)");
        COMPROBAR(!gcn_sdma_do_modelo(0x6900) && !gcn_sdma_do_modelo(0x15DD) && !gcn_sdma_do_modelo(0x0000) && !gcn_sdma_do_modelo(0x9871),
                  "Topaz, Raven, 0 y huecos: no");
        int n_sdma = 0;
        bool bien = true;
        for (int i = 0; i < gcn_n_modelos(); i++) {
            const gcn_modelo_t *a = gcn_modelo_n(i);
            const gcn_sdma_familia_t *g = gcn_sdma_do_modelo(a->id);
            if (!g) continue;
            n_sdma++;
            if (g->gen != a->gen || strncmp(a->nome, g->nome, strlen(g->nome))) bien = false;
            for (int c = 0; c < a->crtcs; c++) if (gcn_sdma_crtc_desloc(g->dce, c) == 0xFFFFFFFFu) bien = false;
            if (0x6E70 + gcn_sdma_crtc_desloc(g->dce, a->crtcs - 1) >= 0x20000) bien = false;
        }
        COMPROBAR(bien && n_sdma == 11 + 12 + 22 + 16 + 16 + 9 + 2 + 5 + 1, "94 modelos por el SDMA, cada uno con su familia y controladores");
        COMPROBAR(!gcn_sdma_familia(GCN_FAM_POLARIS) && !gcn_sdma_familia(GCN_FAM_NENHUMA) && gcn_sdma_familia(GCN_FAM_CARRIZO),
                  "familias con SDMA");
    }

    /* 3. Controladores de pantalla de DCE 8/10/11. */
    COMPROBAR(gcn_sdma_crtc_desloc(8, 1) == 0xC00 && gcn_sdma_crtc_desloc(8, 5) == 0xBC00 && gcn_sdma_crtc_desloc(8, 6) == 0xFFFFFFFFu,
              "DCE 8: los de Evergreen (cikd.h)");
    COMPROBAR(gcn_sdma_crtc_desloc(11, 0) == 0 && gcn_sdma_crtc_desloc(11, 1) == 0x800 && gcn_sdma_crtc_desloc(11, 2) == 0x1000 &&
              gcn_sdma_crtc_desloc(11, 3) == 0x9800 && gcn_sdma_crtc_desloc(11, 6) == 0xB000 && gcn_sdma_crtc_desloc(10, 2) == 0x1000 &&
              gcn_sdma_crtc_desloc(11, 7) == 0xFFFFFFFFu && gcn_sdma_crtc_desloc(6, 0) == 0xFFFFFFFFu, "DCE 10/11: los de vid.h");
    {
        const gcn_crtc_t bom = { 1, 1, 0x00100002u, 0x00000000u, 0xF4, 1366, 0, 0 };
        const uint64_t mc = 0xF400000000ull;
        gcn_crtc_t c = bom;
        COMPROBAR(gcn_sdma_crtc_mostra(&c, mc, 1366), "controlador lineal alineado, 32 bits, VRAM arriba");
        c = bom; c.grph_control = 0x00000002u; COMPROBAR(gcn_sdma_crtc_mostra(&c, mc, 1366), "lineal general");
        c = bom; c.grph_control = 0x00900002u; COMPROBAR(!gcn_sdma_crtc_mostra(&c, mc, 1366), "modo de mosaico 9 (bit 23): no");
        c = bom; c.grph_control = 0x00400002u; COMPROBAR(!gcn_sdma_crtc_mostra(&c, mc, 1366), "mosaico 2D");
        c = bom; c.pitch = 1376;               COMPROBAR(!gcn_sdma_crtc_mostra(&c, mc, 1366), "otro pitch");
        c = bom; c.superficie_alta = 0;        COMPROBAR(!gcn_sdma_crtc_mostra(&c, mc, 1366), "otro byte alto");
        c = bom; c.crtc_control = 0;           COMPROBAR(!gcn_sdma_crtc_mostra(&c, mc, 1366), "apagado");
    }

    /* 4. El SDMA de software: rectángulos por el anillo, como la CPU (fila a fila y por subventanas). */
    for (int v = 0; v < 6; v++) {
        modo_ordem = v % 3;
        por_janela = v >= 3;
        for (uint32_t i = 0; i < TOTAL; i++) vram[i] = i * 2654435761u;
        memcpy(ref, vram + PASSO, sizeof ref);
        copia(0, 0, 7, 3, 60, 30);
        copia(20, 15, 11, 9, 70, 25);
        copia(30, 36, 36, 36, 60, 8);
        copia(40, 20, 33, 20, 50, 10);
        copia(0, 0, 0, 1, PASSO, A - 1);
        copia(0, 1, 0, 0, PASSO, A - 1);
        for (int k = 0; k < 1200; k++) {
            int l = 1 + (int)aleat(L), a = 1 + (int)aleat(A);
            int ox = (int)aleat((uint32_t)(L - l + 1)), oy = (int)aleat((uint32_t)(A - a + 1));
            int dx = (int)aleat((uint32_t)(L - l + 1)), dy = aleat(3) ? (int)aleat((uint32_t)(A - a + 1)) : oy;
            copia(ox, oy, dx, dy, l, a);
            if (k % 3 == 0) enche((int)aleat((uint32_t)(L - l + 1)), (int)aleat((uint32_t)(A - a + 1)), l, a, aleat(0x1000000));
        }
        enche(0, 5, PASSO, 40, 0x00123456u);
        enche(L - 1, A - 1, 1, 1, 0x00FFFFFFu);
    }
    COMPROBAR(wptr == rptr, "el anillo queda vacío");
    COMPROBAR(janelas > 2000, "las copias por subventana pasan por el anillo");
    /* Cuántos paquetes: un rectángulo sin solape es uno solo; con 2 filas de desplazamiento, una franja cada 2 filas. */
    {
        por_janela = true;
        int antes = janelas;
        copia(0, 0, 100, 50, 90, 60);
        COMPROBAR(janelas - antes == 1, "sin solape: una subventana");
        antes = janelas;
        copia(0, 10, 4, 12, 190, 44);
        COMPROBAR(janelas - antes == 22, "44 filas bajadas 2: 22 subventanas");
        antes = janelas;
        copia(4, 12, 0, 10, 190, 44);
        COMPROBAR(janelas - antes == 22, "44 filas subidas 2: 22 subventanas");
        antes = janelas;
        copia(10, 30, 14, 30, 100, 12);
        COMPROBAR(janelas - antes == 2 * ((12 + RASC_F - 1) / RASC_F), "misma fila con solape: por la zona de paso");
    }

    /* 4b. La elección del modo del 2D (acel_modo.h, D608): los números de las pruebas en el 745 G3 y otros. */
    COMPROBAR(acel_decidir_modo(48, 88, false, false, 0) == ACEL_MODO_GPU, "la GPU gana en copias: GPU (como siempre)");
    COMPROBAR(acel_decidir_modo(130, 88, false, true, 10) == ACEL_MODO_GPU, "hasta 1,5 veces la CPU: GPU");
    COMPROBAR(acel_decidir_modo(810, 340, false, true, 300) == ACEL_MODO_RELLENOS, "745 G3: copias lentas, rellenos más rápidos: mixto");
    COMPROBAR(acel_decidir_modo(810, 340, false, true, 340) == ACEL_MODO_RELLENOS, "rellenos iguales a la CPU: mixto");
    COMPROBAR(acel_decidir_modo(810, 340, false, true, 341) == ACEL_MODO_CPU, "rellenos también lentos: CPU");
    COMPROBAR(acel_decidir_modo(810, 340, false, false, 0) == ACEL_MODO_CPU, "rellenos sin medir (fallaron): CPU");
    COMPROBAR(acel_decidir_modo(810, 340, true, true, 100) == ACEL_MODO_VOLCADO, "con volcado (D434) manda el volcado");

    /* 5. El microcódigo de verdad. */
    provar_firmware(dir_fw);

    printf("%d comprobaciones, %d paquetes del SDMA de software\n", verificacoes, pacotes);
    if (falhas) { printf("%d fallos\n", falhas); return 1; }
    printf("todo bien\n");
    return 0;
}
