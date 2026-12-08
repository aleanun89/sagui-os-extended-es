// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_sdma.c - familias con 2D por el SDMA, cabecera del microcódigo, paquetes del
 * SDMA v2/v3 y controladores de pantalla de DCE 8/10/11 (D608). Lógica pura: se
 * prueba también en el PC (tests/gcn_sdma_unidad.c). Ver gcn_sdma.h; el código es
 * propio, con los números de amdgpu (Linux 6.6 y 4.13, MIT/X11; docs/terceros.md). */
#include "gcn_sdma.h"

#ifdef R600_ANFITRION
#include <stdio.h>
#define FORMATAR snprintf
#else
#include "console.h"
#define FORMATAR snformatar
#endif

/* Las familias, con el microcódigo que pide amdgpu (cik_sdma_init_microcode, sdma_v3_0_init_microcode). Los de CIK
 * son los mismos bytes en las cinco (y que radeon/<familia>_sdma.bin). Solo el SDMA 0: el 1 no se usa (D608). */
static const gcn_sdma_familia_t familias[] = {
    { GCN_FAM_BONAIRE, GCN_GEN_CIK, 8, 2, false, false, "Bonaire", "amdgpu/bonaire_sdma.bin" },
    { GCN_FAM_HAWAII,  GCN_GEN_CIK, 8, 2, false, false, "Hawaii",  "amdgpu/hawaii_sdma.bin" },
    { GCN_FAM_KAVERI,  GCN_GEN_CIK, 8, 2, true,  false, "Kaveri",  "amdgpu/kaveri_sdma.bin" },
    { GCN_FAM_KABINI,  GCN_GEN_CIK, 8, 2, true,  false, "Kabini",  "amdgpu/kabini_sdma.bin" },
    { GCN_FAM_MULLINS, GCN_GEN_CIK, 8, 2, true,  false, "Mullins", "amdgpu/mullins_sdma.bin" },
    { GCN_FAM_TONGA,   GCN_GEN_VI, 10, 3, false, false, "Tonga",   "amdgpu/tonga_sdma.bin" },
    { GCN_FAM_FIJI,    GCN_GEN_VI, 10, 3, false, false, "Fiji",    "amdgpu/fiji_sdma.bin" },
    { GCN_FAM_CARRIZO, GCN_GEN_VI, 11, 3, true,  true,  "Carrizo", "amdgpu/carrizo_sdma.bin" },
    { GCN_FAM_STONEY,  GCN_GEN_VI, 11, 3, true,  false, "Stoney",  "amdgpu/stoney_sdma.bin" },
};
#define N_FAMILIAS (int)(sizeof familias / sizeof familias[0])

const gcn_sdma_familia_t *gcn_sdma_familia(int fam)
{
    for (int i = 0; i < N_FAMILIAS; i++)
        if (familias[i].fam == fam) return &familias[i];
    return NULL;
}

const gcn_sdma_familia_t *gcn_sdma_do_modelo(uint16_t id)
{
    const gcn_modelo_t *m = gcn_modelo(id);
    if (!m || !m->fam) return NULL;
    const gcn_sdma_familia_t *f = gcn_sdma_familia(m->fam);
    return f && f->gen == m->gen ? f : NULL;
}

uint32_t gcn_sdma_crtc_desloc(int dce, int n)
{
    /* cikd.h (DCE 8, los de Evergreen) y vid.h (DCE 10/11), en bytes. */
    static const uint32_t d8[6]  = { 0x0000, 0x0C00, 0x9800, 0xA400, 0xB000, 0xBC00 };
    static const uint32_t d11[7] = { 0x0000, 0x0800, 0x1000, 0x9800, 0xA000, 0xA800, 0xB000 };
    if (dce == 8) return n >= 0 && n < 6 ? d8[n] : 0xFFFFFFFFu;
    if (dce == 10 || dce == 11) return n >= 0 && n < 7 ? d11[n] : 0xFFFFFFFFu;
    return 0xFFFFFFFFu;
}

bool gcn_sdma_crtc_mostra(const gcn_crtc_t *c, uint64_t mc_tela, uint32_t pitch_px)
{
    if (!(c->crtc_control & 1) || !(c->grph_enable & 1)) return false;
    uint32_t gc = c->grph_control;
    if ((gc & 3) != 2) return false;               /* GRPH_DEPTH: 32 bits */
    if ((gc >> 8) & 7) return false;               /* GRPH_FORMAT: ARGB8888 */
    if (((gc >> 20) & 0xF) > 1) return false;      /* GRPH_ARRAY_MODE (4 bits): lineal general o alineado */
    if (c->pitch != pitch_px || c->off_x || c->off_y) return false;
    if (mc_tela & 0xFFu) return false;
    if (mc_tela >> 40) return false;
    uint64_t sup = ((uint64_t)(c->superficie_alta & 0xFFu) << 32) | (c->superficie & 0xFFFFFF00u);
    return sup == mc_tela;
}

uint32_t gcn_crc32(const uint8_t *b, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {
        c ^= b[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static bool fw_analisar(const uint8_t *b, uint32_t n, int ip, uint16_t maior, uint32_t cab_min, const char *bloco, gcn_fw_t *f,
                        char *motivo, int nm)
{
    if (!b || n < 48) { FORMATAR(motivo, (size_t)nm, "archivo de %u bytes: no llega a la cabecera (48)", n); return false; }
    f->tam_total = le32(b);          f->tam_cabeca = le32(b + 4);
    f->cab_maior = le16(b + 8);      f->cab_menor = le16(b + 10);
    f->ip_maior = le16(b + 12);      f->ip_menor = le16(b + 14);
    f->versao = le32(b + 16);        f->ucode_bytes = le32(b + 20);
    f->ucode_desloc = le32(b + 24);  f->crc_cabeca = le32(b + 28);
    f->versao_funcoes = le32(b + 32);
    f->jt_desloc = le32(b + 40);     f->jt_tam = le32(b + 44);
    f->crc32 = gcn_crc32(b, n);
    /* amdgpu_ucode_validate: el tamaño de la cabecera es el del archivo. */
    if (f->tam_total != n) { FORMATAR(motivo, (size_t)nm, "la cabecera dice %u bytes y el archivo tiene %u", f->tam_total, n); return false; }
    if (f->cab_maior != maior) {
        FORMATAR(motivo, (size_t)nm, "cabecera %u.%u (se esperaba la %u.x)", f->cab_maior, f->cab_menor, maior);
        return false;
    }
    if (f->tam_cabeca < cab_min || f->tam_cabeca > n) { FORMATAR(motivo, (size_t)nm, "cabecera de %u bytes", f->tam_cabeca); return false; }
    if (f->ip_maior != (uint16_t)ip) {
        FORMATAR(motivo, (size_t)nm, "es del %s %u.%u y esta tarjeta lleva el %d", bloco, f->ip_maior, f->ip_menor, ip);
        return false;
    }
    if (!f->ucode_bytes || (f->ucode_bytes & 3) || f->ucode_bytes > GCN_FW_MAX_UCODE) {
        FORMATAR(motivo, (size_t)nm, "microcodigo de %u bytes", f->ucode_bytes);
        return false;
    }
    if (f->ucode_desloc < f->tam_cabeca || (f->ucode_desloc & 3) || f->ucode_desloc > n || f->ucode_bytes > n - f->ucode_desloc) {
        FORMATAR(motivo, (size_t)nm, "el microcodigo (%u bytes desde %u) se sale del archivo (%u)", f->ucode_bytes, f->ucode_desloc, n);
        return false;
    }
    return true;
}

bool gcn_fw_analisar(const uint8_t *b, uint32_t n, int ip_sdma, gcn_fw_t *f, char *motivo, int nm)
{
    return fw_analisar(b, n, ip_sdma, 1, 48, "SDMA", f, motivo, nm);
}

bool gcn_fw_analisar_gfx(const uint8_t *b, uint32_t n, int ip_gfx, bool rlc, gcn_fw_t *f, char *motivo, int nm)
{
    /* gfx_firmware_header_v1_0: 44 bytes; rlc_firmware_header_v2_0: más (las listas de guardar y restaurar; 104 en Carrizo). */
    if (!fw_analisar(b, n, ip_gfx, rlc ? 2 : 1, rlc ? 64u : 44u, rlc ? "RLC" : "CP", f, motivo, nm)) return false;
    /* gfx_firmware_header_v1_0: ucode_feature_version (32), jt_offset (36), jt_size (40); el RLC no usa la tabla. */
    f->jt_desloc = rlc ? 0 : le32(b + 36);
    f->jt_tam = rlc ? 0 : le32(b + 40);
    return true;
}

/* Los archivos de linux-firmware (etiqueta 20241110) que van en firmware/amdgpu/ (tools/firmware_amdgpu.sh tiene sus
 * SHA-256): tamaño y CRC-32 del archivo entero. Uno distinto no se carga (D608). */
static const struct { const char *nome; uint32_t tam, crc; } conhecidos[] = {
    { "amdgpu/carrizo_sdma.bin",  10624, 0xC438A53Cu },
    { "amdgpu/carrizo_sdma1.bin", 10624, 0xC438A53Cu },
    { "amdgpu/stoney_sdma.bin",   10624, 0x71ED6E50u },
    { "amdgpu/tonga_sdma.bin",    10644, 0xFF6A8EC9u },
    { "amdgpu/fiji_sdma.bin",     10644, 0x29CF6481u },
    { "amdgpu/bonaire_sdma.bin",   4456, 0xC38721A2u },
    { "amdgpu/hawaii_sdma.bin",    4456, 0xC38721A2u },
    { "amdgpu/kaveri_sdma.bin",    4456, 0xC38721A2u },
    { "amdgpu/kabini_sdma.bin",    4456, 0xC38721A2u },
    { "amdgpu/mullins_sdma.bin",   4456, 0xC38721A2u },
    /* r3c (D618): el CP y el RLC de Carrizo (gfx8). El MEC (cómputo) no hace falta para el 3D. */
    { "amdgpu/carrizo_pfp.bin",   17024, 0x1C6DC0E5u },
    { "amdgpu/carrizo_me.bin",    17024, 0x953C3ACAu },
    { "amdgpu/carrizo_ce.bin",     8832, 0x13DBAEBDu },
    { "amdgpu/carrizo_rlc.bin",   18836, 0xC93D8877u },
};

static bool iguais(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

bool gcn_fw_conhecido(const char *nome, uint32_t tam, uint32_t crc32)
{
    for (unsigned i = 0; i < sizeof conhecidos / sizeof conhecidos[0]; i++)
        if (iguais(conhecidos[i].nome, nome)) return conhecidos[i].tam == tam && conhecidos[i].crc == crc32;
    return false;
}

int sdma_pkt_copiar(uint32_t *p, uint64_t dst, uint64_t src, uint32_t bytes)
{
    if (bytes == 0 || bytes > SDMA_MAX_BYTES) return 0;
    p[0] = SDMA_CABECA(SDMA_OP_COPY, SDMA_SUBOP_LINEAR, 0);
    p[1] = bytes;
    p[2] = 0;                       /* sin cambio de orden de bytes en origen ni destino */
    p[3] = (uint32_t)src;
    p[4] = (uint32_t)(src >> 32);
    p[5] = (uint32_t)dst;
    p[6] = (uint32_t)(dst >> 32);
    return SDMA_PKT_COPIAR_DW;
}

int sdma_pkt_encher(uint32_t *p, uint64_t dst, uint32_t valor, uint32_t bytes)
{
    if (bytes == 0 || bytes > SDMA_MAX_BYTES || (bytes & 3) || (dst & 3)) return 0;
    p[0] = SDMA_CABECA(SDMA_OP_CONST_FILL, 0, SDMA_FILL_DW);
    p[1] = (uint32_t)dst;
    p[2] = (uint32_t)(dst >> 32);
    p[3] = valor;
    p[4] = bytes;
    return SDMA_PKT_ENCHER_DW;
}

int sdma_pkt_escrever(uint32_t *p, uint64_t dst, uint32_t valor)
{
    p[0] = SDMA_CABECA(SDMA_OP_WRITE, SDMA_SUBOP_LINEAR, 0);
    p[1] = (uint32_t)dst & 0xFFFFFFFCu;
    p[2] = (uint32_t)(dst >> 32);
    p[3] = 1;                       /* palabras que siguen */
    p[4] = valor;
    return SDMA_PKT_ESCREVER_DW;
}

int sdma_pkt_valla(uint32_t *p, uint64_t dst, uint32_t valor)
{
    p[0] = SDMA_CABECA(SDMA_OP_FENCE, 0, 0);
    p[1] = (uint32_t)dst & 0xFFFFFFFCu;
    p[2] = (uint32_t)(dst >> 32);
    p[3] = valor;
    return SDMA_PKT_VALLA_DW;
}

int sdma_pkt_copiar_janela(uint32_t *p, bool cik, uint64_t dst, int dx, int dy, uint32_t dpitch_px, uint64_t src, int ox,
                           int oy, uint32_t opitch_px, int l, int a)
{
    if (l <= 0 || a <= 0 || dx < 0 || dy < 0 || ox < 0 || oy < 0) return 0;
    if (dx + l >= SDMA_JANELA_MAX || ox + l >= SDMA_JANELA_MAX || dy + a >= SDMA_JANELA_MAX || oy + a >= SDMA_JANELA_MAX)
        return 0;
    if (!dpitch_px || !opitch_px || dpitch_px > SDMA_JANELA_MAX || opitch_px > SDMA_JANELA_MAX) return 0;
    if ((uint32_t)(dx + l) > dpitch_px || (uint32_t)(ox + l) > opitch_px) return 0;
    if ((dst | src) & 3) return 0;
    /* El pitch de capa no se usa con profundidad 1; se pone el de 16384 filas (cabe en 28 bits). */
    p[0] = SDMA_CABECA(SDMA_OP_COPY, SDMA_SUBOP_JANELA, 0) | (2u << 29);   /* 4 bytes por elemento */
    p[1] = (uint32_t)src;
    p[2] = (uint32_t)(src >> 32);
    p[3] = (uint32_t)ox | (uint32_t)oy << 16;
    p[4] = (opitch_px - 1u) << 16;
    p[5] = (opitch_px * (uint32_t)SDMA_JANELA_MAX - 1u) & 0x0FFFFFFFu;
    p[6] = (uint32_t)dst;
    p[7] = (uint32_t)(dst >> 32);
    p[8] = (uint32_t)dx | (uint32_t)dy << 16;
    p[9] = (dpitch_px - 1u) << 16;
    p[10] = (dpitch_px * (uint32_t)SDMA_JANELA_MAX - 1u) & 0x0FFFFFFFu;
    if (cik) {
        p[11] = (uint32_t)l | (uint32_t)a << 16;   /* GFX7: sin restar 1 (y profundidad 0, como radeonsi) */
        p[12] = 0;
    } else {
        p[11] = (uint32_t)(l - 1) | (uint32_t)(a - 1) << 16;
        p[12] = 0;
    }
    return SDMA_PKT_JANELA_DW;
}

bool gcn_copiar_ret_janela(const r600_geo_t *g, const gcn_saida_janela_t *s, int ox, int oy, int dx, int dy, int l, int a)
{
    if (l <= 0 || a <= 0 || (ox == dx && oy == dy)) return true;
    uint32_t t = g->mc_tela;
    bool toca = ox < dx + l && dx < ox + l && oy < dy + a && dy < oy + a;
    if (!toca) return s->janela(s->ctx, t, dx, dy, t, ox, oy, l, a);
    if (dy == oy) {
        /* Misma fila y se solapan: por la zona de paso, en franjas de sus filas. */
        if (g->filas_rascunho < 1) return false;
        uint32_t r = g->mc_rascunho;
        for (int j0 = 0; j0 < a; j0 += g->filas_rascunho) {
            int fa = a - j0 < g->filas_rascunho ? a - j0 : g->filas_rascunho;
            if (!s->janela(s->ctx, r, 0, 0, t, ox, oy + j0, l, fa) || !s->barreira(s->ctx)) return false;
            if (!s->janela(s->ctx, t, dx, dy + j0, r, 0, 0, l, fa) || !s->barreira(s->ctx)) return false;
        }
        return true;
    }
    /* Filas distintas que se solapan: franjas de como mucho |dy - oy| filas (su origen y su destino no se tocan),
     * desde el lado al que se mueve el rectángulo. */
    int sh = dy > oy ? dy - oy : oy - dy;
    if (dy > oy) {
        for (int j1 = a; j1 > 0; j1 -= sh) {
            int m = j1 < sh ? j1 : sh, j0 = j1 - m;
            if (!s->janela(s->ctx, t, dx, dy + j0, t, ox, oy + j0, l, m)) return false;
        }
    } else {
        for (int j0 = 0; j0 < a; j0 += sh) {
            int m = a - j0 < sh ? a - j0 : sh;
            if (!s->janela(s->ctx, t, dx, dy + j0, t, ox, oy + j0, l, m)) return false;
        }
    }
    return true;
}

bool gcn_copiar_superficie(bool janela, bool cik, gcn_emitir_t emitir, void *ctx, uint64_t dst, uint32_t dp, int dx, int dy,
                           uint64_t src, uint32_t sp, int ox, int oy, int l, int a)
{
    uint32_t p[SDMA_PKT_JANELA_DW];
    if (l <= 0 || a <= 0 || dx < 0 || dy < 0 || ox < 0 || oy < 0 || !dp || !sp || ((dp | sp) & 3u) || ((dst | src) & 3u)) return false;
    if (janela) {
        int ax = (int)((src & 0xFFu) >> 2), bx = (int)((dst & 0xFFu) >> 2);
        int n = sdma_pkt_copiar_janela(p, cik, dst & ~0xFFull, dx + bx, dy, dp / 4u, src & ~0xFFull, ox + ax, oy, sp / 4u, l, a);
        if (n) return emitir(ctx, p, n);
    }
    if ((uint32_t)l * 4u > SDMA_MAX_BYTES) return false;
    for (int j = 0; j < a; j++) {
        int n = sdma_pkt_copiar(p, dst + (uint64_t)(uint32_t)(dy + j) * dp + (uint32_t)dx * 4u,
                                src + (uint64_t)(uint32_t)(oy + j) * sp + (uint32_t)ox * 4u, (uint32_t)l * 4u);
        if (!n || !emitir(ctx, p, n)) return false;
    }
    return true;
}
