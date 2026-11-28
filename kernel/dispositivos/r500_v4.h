// SPDX-License-Identifier: GPL-2.0-or-later
/* r500_v4.h - gpu3d v4 en las Radeon R5xx (D490): lo que no toca hardware y se prueba en el PC (tests/r500_v4_unidad.c).
 *
 *   - la comprobación de los programas que manda la libsgl (G3D4_FMT_R500, gpu3d_r5_prog_t de abi.h): campos, límites,
 *     registros dentro de lo declarado, sin control de flujo, sin direccionamiento relativo, la salida al final. Un programa
 *     raro no llega nunca al PVS ni al US: el dibujo se rechaza y la libsgl lo hace por la CPU;
 *   - la disposición de las texturas en la VRAM (niveles y caras), la de Mesa para texturas lineales
 *     (r300_texture_desc.c: paso alineado a 8 texels de 32 bits, alto a potencia de 2 con mipmaps o en un cubo, nivel tras
 *     nivel y en un cubo las 6 caras de cada nivel juntas);
 *   - un montón para los recursos v4 (un bloque de la zona 3D, repartido por huecos);
 *   - el estado de un dibujo v4 en órdenes del CP (r5_reg de r500_pacotes.h): vértices (PSC, PVS, VAP), RS, US, texturas,
 *     fragmentos (Z, esténcil de las dos caras, mezcla, máscaras, tijera, caras) y vista;
 *   - los dos programas propios de la limpieza (posición tal cual y un color constante).
 * Referencias (valores y orden; el código es propio, docs/terceros.md): r300_reg.h, r300_emit.c, r300_state.c,
 * r300_state_derived.c, r300_texture.c y r300_texture_desc.c de Mesa 25.2.5 (MIT). */
#ifndef SAGUI_R500_V4_H
#define SAGUI_R500_V4_H
#include "r500_pacotes.h"

/* ------------------------------------------------------------ comprobar los programas */
#define R5V4_PVS_OK_VE   ((1u << 1) | (1u << 2) | (1u << 3) | (1u << 4) | (1u << 6) | (1u << 7) | (1u << 8) | (1u << 9) | (1u << 10) | \
                          (1u << 25) | (1u << 27) | (1u << 28))
#define R5V4_PVS_OK_ME   ((1u << 6) | (1u << 8) | (1u << 11) | (1u << 12) | (1u << 16) | (1u << 17))

static inline int r5v4_motivo(char *m, int nm, const char *t)
{
    if (m && nm > 0) { int i = 0; for (; t[i] && i + 1 < nm; i++) m[i] = t[i]; m[i] = 0; }
    return 0;
}

/* un origen del PVS: tipo y registro dentro de lo declarado, sin modo relativo, swizzles 0-5 */
static inline int r5v4_pvs_src(uint32_t w, const gpu3d_r5_prog_t *h, uint32_t *cls, uint32_t *ind)
{
    *cls = w & 3u; *ind = (w >> 5) & 255u;
    if (w & ((1u << 2) | (1u << 4) | (3u << 29) | (1u << 31))) return 0;
    for (int c = 0; c < 4; c++) if (((w >> (13 + 3 * c)) & 7u) > 5u) return 0;
    if (*cls == 0) return *ind < h->temps;
    if (*cls == 1) return *ind < (h->nent ? h->nent : 1u);
    if (*cls == 2) return *ind < h->consts;
    return 0;
}

/* b, n: el binario tal como llega (cabecera, palabras, un 0). 1 si vale. */
static inline int r5v4_validar_vs(const uint8_t *b, uint32_t n, gpu3d_r5_prog_t *h, char *m, int nm)
{
    if (n < sizeof *h + 1) return r5v4_motivo(m, nm, "VS: corto");
    for (uint32_t i = 0; i < sizeof *h; i++) ((uint8_t *)h)[i] = b[i];
    if (h->magia != G3D4_R5_MAGIA_VS || h->versao != G3D4_R5_VERSAO) return r5v4_motivo(m, nm, "VS: cabecera");
    if (!h->n || h->n > G3D4_R5_VS_INST || !h->temps || h->temps > G3D4_R5_VS_TEMPS || h->consts > G3D4_R5_CONSTS ||
        h->nent > G3D4_ATRIBS || h->ntc > G3D4_R5_VARYINGS) return r5v4_motivo(m, nm, "VS: limites");
    if (n != sizeof *h + h->n * 16u + 1u || b[n - 1]) return r5v4_motivo(m, nm, "VS: tamano");
    const uint8_t *q = b + sizeof *h;
    for (uint32_t i = 0; i < h->n; i++) {
        uint32_t w[4];
        for (int k = 0; k < 4; k++) w[k] = (uint32_t)q[16 * i + 4 * k] | ((uint32_t)q[16 * i + 4 * k + 1] << 8) |
                                           ((uint32_t)q[16 * i + 4 * k + 2] << 16) | ((uint32_t)q[16 * i + 4 * k + 3] << 24);
        uint32_t op = w[0] & 63u, math = (w[0] >> 6) & 1u, macro = (w[0] >> 7) & 1u, dt = (w[0] >> 8) & 15u, di = (w[0] >> 13) & 127u;
        /* ni predicados, ni direccionamiento del destino, ni la otra mitad de la macro */
        if (w[0] & ((1u << 12) | (1u << 26) | (1u << 27) | (1u << 28) | (3u << 29) | (1u << 31))) return r5v4_motivo(m, nm, "VS: bits de destino");
        if (macro ? (math || op != 0) : math ? !((R5V4_PVS_OK_ME >> op) & 1u) : !((R5V4_PVS_OK_VE >> op) & 1u))
            return r5v4_motivo(m, nm, "VS: operacion");
        if (dt == 0 ? di >= h->temps : dt == 2 ? di >= 3u + h->ntc : 1) return r5v4_motivo(m, nm, "VS: destino");
        uint32_t cls[3], ind[3];
        for (int k = 0; k < 3; k++) if (!r5v4_pvs_src(w[k + 1], h, &cls[k], &ind[k])) return r5v4_motivo(m, nm, "VS: origen");
        for (int x = 0; x < 3; x++) for (int y = x + 1; y < 3; y++)
            if (cls[x] == cls[y] && cls[x] != 0 && ind[x] != ind[y]) return r5v4_motivo(m, nm, "VS: dos entradas o constantes");
    }
    return 1;
}

static inline int r5v4_us_addr(uint32_t a, const gpu3d_r5_prog_t *h)
{
    if (a == (1u << 7)) return 1;                       /* sin usar */
    if (a & (1u << 9)) return 0;                        /* relativo */
    if (a & 0x100u) return (a & 255u) < h->consts;
    return a < h->temps;
}

static inline int r5v4_validar_fs(const uint8_t *b, uint32_t n, gpu3d_r5_prog_t *h, char *m, int nm)
{
    if (n < sizeof *h + 1) return r5v4_motivo(m, nm, "FS: corto");
    for (uint32_t i = 0; i < sizeof *h; i++) ((uint8_t *)h)[i] = b[i];
    if (h->magia != G3D4_R5_MAGIA_FS || h->versao != G3D4_R5_VERSAO) return r5v4_motivo(m, nm, "FS: cabecera");
    if (!h->n || h->n > G3D4_R5_FS_INST || h->temps > G3D4_R5_FS_TEMPS || h->consts > G3D4_R5_CONSTS || h->ntc > G3D4_R5_VARYINGS ||
        h->nent != h->ntc || h->temps < 2u + h->ntc || (h->amost >> G3D4_AMOSTRAS) || (h->cubo & ~h->amost))
        return r5v4_motivo(m, nm, "FS: limites");
    if (n != sizeof *h + h->n * 24u + 1u || b[n - 1]) return r5v4_motivo(m, nm, "FS: tamano");
    const uint8_t *q = b + sizeof *h;
    int ult_tex = -1;
    for (uint32_t i = 0; i < h->n; i++) {
        uint32_t w[6];
        for (int k = 0; k < 6; k++) w[k] = (uint32_t)q[24 * i + 4 * k] | ((uint32_t)q[24 * i + 4 * k + 1] << 8) |
                                           ((uint32_t)q[24 * i + 4 * k + 2] << 16) | ((uint32_t)q[24 * i + 4 * k + 3] << 24);
        uint32_t tipo = w[0] & 3u, ultima = (w[0] >> 8) & 1u;
        if (tipo == 2) return r5v4_motivo(m, nm, "FS: control de flujo");
        if (ultima != (i + 1 == h->n)) return r5v4_motivo(m, nm, "FS: LAST");
        /* ni predicados, ni escribir inactivas, ni el resultado de la ALU para saltos */
        if (w[0] & ((7u << 3) | (1u << 6) | (1u << 7) | (1u << 10) | (0x7FFu << 21))) return r5v4_motivo(m, nm, "FS: bits de la instruccion");
        if (tipo == 3) {
            uint32_t unid = (w[1] >> 16) & 15u, inst = (w[1] >> 22) & 7u;
            if (w[1] & ~((15u << 16) | (7u << 22) | (1u << 25) | (1u << 26))) return r5v4_motivo(m, nm, "FS: textura (bits)");
            if (inst != 1 && inst != 2 && inst != 4 && inst != 5) return r5v4_motivo(m, nm, "FS: textura (operacion)");
            if (inst != 2 && !((h->amost >> unid) & 1u)) return r5v4_motivo(m, nm, "FS: unidad no declarada");
            if ((w[2] & 127u) >= h->temps || ((w[2] >> 16) & 127u) >= h->temps || (w[2] & ((1u << 7) | (1u << 23))))
                return r5v4_motivo(m, nm, "FS: textura (registros)");
            if (w[3] || w[4] || w[5]) return r5v4_motivo(m, nm, "FS: textura (palabras de mas)");
            if (i + 1 == h->n) return r5v4_motivo(m, nm, "FS: textura al final");
            ult_tex = (int)i;
            continue;
        }
        (void)ult_tex;
        for (int s = 0; s < 3; s++) {
            if (!r5v4_us_addr((w[1] >> (10 * s)) & 1023u, h) || !r5v4_us_addr((w[2] >> (10 * s)) & 1023u, h))
                return r5v4_motivo(m, nm, "FS: origen");
        }
        /* sin presubtract: ningún argumento elige el origen 3 */
        if ((w[3] & 3u) == 3u || ((w[3] >> 13) & 3u) == 3u || ((w[5] >> 12) & 3u) == 3u ||
            ((w[4] >> 12) & 3u) == 3u || ((w[4] >> 19) & 3u) == 3u || ((w[5] >> 25) & 3u) == 3u) return r5v4_motivo(m, nm, "FS: presubtract");
        uint32_t rop = w[5] & 15u, aop = w[4] & 15u;
        if (rop == 3 || rop == 6 || rop == 7 || rop > 12 || aop == 4 || aop == 5) return r5v4_motivo(m, nm, "FS: operacion");
        if (((w[4] >> 4) & 127u) >= h->temps || ((w[5] >> 4) & 127u) >= h->temps || (w[4] & ((1u << 11) | (3u << 29) | (1u << 31))) ||
            (w[5] & (1u << 11)) || (w[3] & ((3u << 29) | (1u << 31)))) return r5v4_motivo(m, nm, "FS: destino");
        if (tipo == 1 && (w[0] & (15u << 11))) return r5v4_motivo(m, nm, "FS: salida y temporal");
    }
    uint32_t ult = (uint32_t)q[24 * (h->n - 1)] & 3u;
    if (ult != 1) return r5v4_motivo(m, nm, "FS: la ultima no es la salida");
    return 1;
}

/* ------------------------------------------------------------ texturas */
static inline int r5v4_pot2(uint32_t v) { return v && !(v & (v - 1)); }
static inline uint32_t r5v4_prox_pot2(uint32_t v) { uint32_t p = 1; while (p < v) p <<= 1; return p; }

#define R5V4_NIVEIS 12
typedef struct {
    uint32_t niveis, faces;
    uint32_t off[R5V4_NIVEIS];       /* bytes desde el principio, la cara 0 de cada nivel */
    uint32_t passo_px[R5V4_NIVEIS];  /* texels por fila */
    uint32_t alt_al[R5V4_NIVEIS];    /* filas por cara (alineadas) */
    uint32_t face_bytes[R5V4_NIVEIS];
    uint32_t bytes;
    int      passo_proprio;          /* 1: TX_PITCH_EN (NPOT de un nivel, paso de 16) */
} r5v4_disp_t;

/* La disposición de una textura ARGB8888 lineal de larg x alt con «niveis» niveles (cubo: faces = 6). 0 si no se puede
 * (NPOT con mipmaps: sin el paso propio el hardware calcula las direcciones con el ancho). */
static inline int r5v4_dispor(r5v4_disp_t *d, uint32_t larg, uint32_t alt, uint32_t niveis, int cubo)
{
    for (uint32_t i = 0; i < sizeof *d; i++) ((uint8_t *)d)[i] = 0;
    if (!larg || !alt || larg > GPU3D_MAX_LADO || alt > GPU3D_MAX_LADO || !niveis || niveis > R5V4_NIVEIS) return 0;
    d->niveis = niveis; d->faces = cubo ? 6u : 1u;
    int pot = r5v4_pot2(larg) && r5v4_pot2(alt);
    if (!pot && (niveis > 1 || cubo)) return 0;
    d->passo_proprio = !pot;
    uint32_t total = 0;
    for (uint32_t k = 0; k < niveis; k++) {
        uint32_t w = larg >> k ? larg >> k : 1, h = alt >> k ? alt >> k : 1;
        uint32_t p = pot ? (w + 7u) & ~7u : (w + 15u) & ~15u;
        if (niveis > 1 || cubo) h = r5v4_prox_pot2(h);
        d->off[k] = total; d->passo_px[k] = p; d->alt_al[k] = h;
        d->face_bytes[k] = p * 4u * h;
        total += d->face_bytes[k] * d->faces;
    }
    d->bytes = total;
    return 1;
}

/* ------------------------------------------------------------ el montón de los recursos */
#define R5V4_MONTE_N 600
#define R5V4_MONTE_MAGIA 0x4D4F4E54u   /* «MONT»: D493, una marca a cada lado para ver si algo escribe encima */
typedef struct {
    uint32_t magia;
    uint32_t total, n;
    uint32_t off[R5V4_MONTE_N], tam[R5V4_MONTE_N];   /* ordenados por desplazamiento */
    uint32_t fim;                                     /* ~R5V4_MONTE_MAGIA */
} r5v4_monte_t;

static inline void r5v4_monte_iniciar(r5v4_monte_t *m, uint32_t total)
{
    m->magia = R5V4_MONTE_MAGIA; m->fim = ~R5V4_MONTE_MAGIA; m->total = total; m->n = 0;
}
/* D493 (Amilo: n = 0x20202020, texto encima del montón): las marcas y n dentro de su sitio; si no, nada se toca */
static inline int r5v4_monte_ok(const r5v4_monte_t *m)
{
    return m->magia == R5V4_MONTE_MAGIA && m->fim == ~R5V4_MONTE_MAGIA && m->n <= R5V4_MONTE_N;
}

/* devuelve el desplazamiento (alineado a 4 KB) o 0xFFFFFFFF si no cabe */
static inline uint32_t r5v4_monte_criar(r5v4_monte_t *m, uint32_t bytes)
{
    bytes = (bytes + 4095u) & ~4095u;
    if (!r5v4_monte_ok(m) || !bytes || m->n >= R5V4_MONTE_N) return 0xFFFFFFFFu;
    uint32_t pos = 0;
    for (uint32_t i = 0; i <= m->n; i++) {
        uint32_t fim = i < m->n ? m->off[i] : m->total;
        if (fim >= pos && fim - pos >= bytes) {
            for (uint32_t j = m->n; j > i; j--) { m->off[j] = m->off[j - 1]; m->tam[j] = m->tam[j - 1]; }
            m->off[i] = pos; m->tam[i] = bytes; m->n++;
            return pos;
        }
        if (i < m->n) pos = m->off[i] + m->tam[i];
    }
    return 0xFFFFFFFFu;
}

static inline void r5v4_monte_soltar(r5v4_monte_t *m, uint32_t off)
{
    if (!r5v4_monte_ok(m)) return;
    for (uint32_t i = 0; i < m->n; i++)
        if (m->off[i] == off) {
            for (uint32_t j = i; j + 1 < m->n; j++) { m->off[j] = m->off[j + 1]; m->tam[j] = m->tam[j + 1]; }
            m->n--;
            return;
        }
}

/* ------------------------------------------------------------ el estado de un dibujo */
#define R5V4_VAP_CNTL_PVS_SLOTS(x) ((uint32_t)(x) << 0)
#define R5_SU_POLY_OFFSET_ENABLE  0x42B4
#define R5_ZB_STENCILREFMASK_BF   0x4FD4
#define R5_STENCIL_FRONT_BACK     (1u << 4)
#define R5_STENCIL_REFMASK_FB     (1u << 6)
#define R5_FACE_CW                (1u << 2)

/* VAP_CNTL como Mesa (r300_emit.c, r300_emit_vs_state): ranuras y controladores según entradas, salidas y temporales
 * (128 vectores de memoria en la R500); el resto como r5_vap_cntl (D287) */
static inline uint32_t r5v4_vap_cntl(uint32_t fpus, uint32_t nent, uint32_t nsai, uint32_t temps)
{
    uint32_t e = nent ? nent : 1, s = nsai ? nsai : 1, t = temps ? temps : 1;
    uint32_t slots = 128 / e < 128 / s ? 128 / e : 128 / s;
    if (slots > 10) slots = 10;
    uint32_t cntl = 128 / t;
    if (cntl > 5) cntl = 5;
    if (!slots) slots = 1;
    if (!cntl) cntl = 1;
    return slots | (cntl << 4) | (fpus << 8) | (9u << 18);
}

/* El programa de vértices y el formato de los vértices (todos los atributos como 4 floats, en orden: la entrada r es el
 * atributo r), el formato de las salidas y el RS (dos colores a los registros 0 y 1, la coordenada k a 2 + k, 4 componentes). */
static inline void r5v4_estado_programa(g3d_fila_t *f, const gpu3d_r5_prog_t *hv, const uint32_t *pv, const gpu3d_r5_prog_t *hf,
                                        const uint32_t *pf, uint32_t fpus)
{
    uint32_t ne = hv->nent ? hv->nent : 1u, ntc = hv->ntc;
    r5_vaciar(f);
    r5_reg(f, R5_VAP_PVS_FLUSH, 0);
    for (uint32_t r = 0; r < (ne + 1) / 2; r++) {
        uint32_t a = R5_PSC_FLOAT_4 | R5_PSC_COM_SINAL | R5_PSC_DESTINO(2 * r) | (2 * r + 1 == ne ? R5_PSC_ULTIMO : 0);
        uint32_t b = 2 * r + 1 < ne ? (R5_PSC_FLOAT_4 | R5_PSC_COM_SINAL | R5_PSC_DESTINO(2 * r + 1) | (2 * r + 2 == ne ? R5_PSC_ULTIMO : 0)) : 0;
        r5_reg(f, R5_VAP_PSC_0 + r * 4, a | (b << 16));
        r5_reg(f, R5_VAP_PSC_EXT_0 + r * 4, R5_SWZ_XYZW | (2 * r + 1 < ne ? (R5_SWZ_XYZW << 16) : 0));
    }
    r5_reg(f, R5_VAP_PVS_INDICE, 0);
    for (uint32_t i = 0; i < hv->n * 4u; i++) r5_reg(f, R5_VAP_PVS_DADOS, pv[i]);
    r5_reg(f, R5_VAP_PVS_CODE_CNTL_0, 0u | ((hv->n - 1u) << 10) | ((hv->n - 1u) << 20));
    r5_reg(f, R5_VAP_PVS_CODE_CNTL_1, hv->n - 1u);
    r5_reg(f, R5_VAP_PVS_FLOW_CNTL, 0);
    r5_reg(f, R5_VAP_CNTL, r5v4_vap_cntl(fpus, ne, 3u + ntc, hv->temps));
    uint32_t fmt1 = 0;
    for (uint32_t k = 0; k < ntc; k++) fmt1 |= 4u << (3 * k);
    r5_reg(f, R5_VAP_OUT_VTX_FMT_0, 7u);
    r5_reg(f, R5_VAP_OUT_VTX_FMT_1, fmt1);
    r5_reg(f, R5_VAP_VTX_SIZE, ne * 4u);
    /* RS (r300_state_derived.c, r300_update_rs_block; r500_rs_tex/r500_rs_col) */
    uint32_t ni = ntc > 2 ? ntc : 2u;
    r5_reg(f, R5_RS_COUNT, (4u * ntc) | (2u << 7) | R5_RS_ALTA_RES);
    r5_reg(f, R5_RS_INST_COUNT, ni - 1u);
    for (uint32_t i = 0; i < ni; i++) {
        uint32_t ip = i < ntc ? (4u * i) | ((4u * i + 1u) << 6) | ((4u * i + 2u) << 12) | ((4u * i + 3u) << 18)
                              : R5_RS_K0 | (R5_RS_K0 << 6) | (R5_RS_K0 << 12) | (R5_RS_K1 << 18);
        if (i < 2) ip |= i << 24;
        r5_reg(f, R5_RS_IP_0 + i * 4, ip);
        uint32_t in = 0;
        if (i < ntc) in |= i | R5_RS_TEX_ESCREVE | ((2u + i) << 5);
        if (i < 2) in |= (i << 12) | R5_RS_COR_ESCREVE | (i << 18);
        r5_reg(f, R5_RS_INST_0 + i * 4, in);
    }
    /* el programa de fragmentos */
    r5_reg(f, R5_US_FC_CTRL, 0);
    r5_reg(f, R5_US_PIXSIZE, hf->temps - 1u);
    r5_reg(f, R5_US_CODE_ADDR, 0u | ((hf->n - 1u) << 16));
    r5_reg(f, R5_US_CODE_RANGE, 0u | ((hf->n - 1u) << 16));
    r5_reg(f, R5_US_CODE_OFFSET, 0);
    r5_reg(f, R5_GA_US_INDICE, 0);
    for (uint32_t i = 0; i < hf->n * 6u; i++) r5_reg(f, R5_GA_US_DADOS, pf[i]);
}

/* las constantes de vértices (en la memoria del PVS, como D457) y las de fragmentos; k: bits de float */
static inline void r5v4_constantes_vs(g3d_fila_t *f, const uint32_t *k, uint32_t n)
{
    r5_reg(f, R5_VAP_PVS_FLUSH, 0);
    if (!n) { r5_reg(f, R5_VAP_PVS_CONST_CNTL, 0); return; }
    r5_reg(f, R5_VAP_PVS_INDICE, R5_PVS_CONST_INDICE);
    for (uint32_t i = 0; i < n * 4u; i++) r5_reg(f, R5_VAP_PVS_DADOS, k[i]);
    r5_reg(f, R5_VAP_PVS_CONST_CNTL, (n - 1u) << 16);
}
static inline void r5v4_constantes_fs(g3d_fila_t *f, const uint32_t *k, uint32_t n)
{
    if (!n) return;
    r5_reg(f, R5_GA_US_INDICE, 1u << 16);   /* GA_US_VECTOR_INDEX: tipo constante, desde la 0 */
    for (uint32_t i = 0; i < n * 4u; i++) r5_reg(f, R5_GA_US_DADOS, k[i]);
}

/* una unidad de textura (r300_texture.c y r300_state_derived.c): 2D o cubo, niveles, filtros, repetición */
typedef struct {
    uint32_t gpu;                    /* dirección del nivel 0 (cara 0) en el mapa de la tarjeta */
    uint32_t larg, alt, niveis, passo_px;
    int      cubo, passo_proprio;
    uint32_t min_img, min_mip, mag_img, wrap_s, wrap_t;   /* los de gpu3d_v4_amostra_t */
} r5v4_tex_t;

static inline int r5v4_tex_valida(const r5v4_tex_t *t)
{
    /* sin el paso propio no hay potencia de 2: ni repetir ni reflejar con NPOT (como D287) */
    if (t->passo_proprio && (t->wrap_s != 1 || t->wrap_t != 1)) return 0;
    if (t->passo_proprio && t->min_mip) return 0;
    return 1;
}

static inline void r5v4_estado_unidade(g3d_fila_t *f, uint32_t u, const r5v4_tex_t *t)
{
    static const uint8_t wrap[3] = { 0, 2, 1 };   /* REPEAT, CLAMP_TO_EDGE, MIRRORED_REPEAT -> R300_TX_REPEAT/CLAMP_TO_EDGE/MIRRORED */
    uint32_t mip = t->niveis > 1 ? t->min_mip : 0;
    uint32_t f0 = (uint32_t)wrap[t->wrap_s > 2 ? 1 : t->wrap_s] | ((uint32_t)wrap[t->wrap_t > 2 ? 1 : t->wrap_t] << 3) | (2u << 6) |
                  (t->mag_img ? R5_TX_MAG_LINEAR : R5_TX_MAG_PROXIMO) | (t->min_img ? R5_TX_MIN_LINEAR : R5_TX_MIN_PROXIMO) |
                  (mip << 13) | (u << 28);
    uint32_t lados = ((t->larg - 1u) & 0x7FFu) | (((t->alt - 1u) & 0x7FFu) << 11);
    uint32_t niv = mip ? t->niveis - 1u : 0u;
    r5_reg(f, R5_TX_FILTER0_0 + u * 4, f0);
    r5_reg(f, R5_TX_FILTER1_0 + u * 4, 0);
    r5_reg(f, R5_TX_BORDER_COLOR_0 + u * 4, 0);
    r5_reg(f, R5_TX_FORMAT0_0 + u * 4, lados | (niv << 26) | (t->passo_proprio ? R5_TX_PASSO_PROPRIO : 0));
    r5_reg(f, R5_TX_FORMAT1_0 + u * 4, R5_TX_ARGB8888 | (t->cubo ? (2u << 25) : 0));
    r5_reg(f, R5_TX_FORMAT2_0 + u * 4, t->passo_proprio ? (t->passo_px - 1u) & 0x3FFFu : 0);
    r5_reg(f, R5_TX_OFFSET_0 + u * 4, t->gpu & ~31u);
    r5_reg(f, R5_US_FORMAT0_0 + u * 4, lados);
}

/* Lo de fragmentos de un dibujo v4: Z, esténcil (las dos caras), mezcla, máscara, tijera, caras y vista.
 * larg/alt: el destino; com_estencil: el Z del destino tiene esténcil. 0 si algo no se puede (la libsgl lo dibuja por la CPU). */
static inline uint32_t r5v4_func(uint32_t f) { static const uint8_t m[8] = { 0, 1, 3, 2, 5, 6, 4, 7 }; return m[f & 7]; }
static inline uint32_t r5v4_opest(uint32_t o) { static const uint8_t m[8] = { 0, 1, 2, 3, 4, 6, 7, 5 }; return m[o & 7]; }
static inline uint32_t r5v4_fator(uint32_t f) { return f < 10 ? 32u + f : f == 14 ? 42u : 0u; }
static inline uint32_t r5v4_eq(uint32_t q) { return q == 1 ? (2u << 12) : q == 2 ? (6u << 12) : 0u; }

static inline int r5v4_estado_frag(g3d_fila_t *f, const gpu3d_v4_estado_t *e, int larg, int alt, int tem_z, int com_estencil)
{
    if (e->off_on) return 0;   /* polygon offset: sin coma flotante en el kernel para las escalas de Mesa; por la CPU */
    if (e->mez_on && (r5v4_fator(e->src_rgb) == 0 || r5v4_fator(e->dst_rgb) == 0 || r5v4_fator(e->src_a) == 0 || r5v4_fator(e->dst_a) == 0))
        return 0;              /* el color constante de la mezcla (fixed10 en la R500): por la CPU */
    if (e->est_on && !com_estencil) return 0;
    uint32_t zc = 0, zs = 0, rm = 0, rmbf = 0;
    if (tem_z && e->z_on) { zc |= R5_Z_LIGADO | (e->z_escrita ? R5_Z_ESCREVE : 0u); zs |= r5v4_func(e->z_func); }
    if (tem_z && e->est_on) {
        const gpu3d_v4_est_t *a = &e->est[0], *b = &e->est[1];
        zc |= 1u | R5_STENCIL_FRONT_BACK | R5_STENCIL_REFMASK_FB;
        zs |= (r5v4_func(a->func) << 3) | (r5v4_opest(a->falha) << 6) | (r5v4_opest(a->zpassa) << 9) | (r5v4_opest(a->zfalha) << 12);
        zs |= (r5v4_func(b->func) << 15) | (r5v4_opest(b->falha) << 18) | (r5v4_opest(b->zpassa) << 21) | (r5v4_opest(b->zfalha) << 24);
        rm = (a->ref & 255u) | ((a->masc_v & 255u) << 8) | ((a->masc_e & 255u) << 16);
        rmbf = (b->ref & 255u) | ((b->masc_v & 255u) << 8) | ((b->masc_e & 255u) << 16);
    }
    r5_reg(f, R5_ZB_CNTL, zc);
    r5_reg(f, R5_ZB_ZSTENCILCNTL, zs);
    r5_reg(f, R5_ZB_STENCILREFMASK, rm);
    r5_reg(f, R5_ZB_STENCILREFMASK_BF, rmbf);
    r5_reg(f, R5_FG_ALPHA_FUNC, 0);
    uint32_t mc = e->masc_cor;
    r5_reg(f, R5_RB3D_MASCARA, ((mc & 4u) ? 1u : 0u) | ((mc & 2u) ? 2u : 0u) | ((mc & 1u) ? 4u : 0u) | ((mc & 8u) ? 8u : 0u));
    r5_reg(f, R5_RB3D_ROPCNTL, 0);
    if (e->mez_on) {
        r5_reg(f, R5_RB3D_CBLEND, R5_BLEND_LIGADO | (1u << 1) | R5_BLEND_LER_DESTINO | r5v4_eq(e->eq_rgb) |
                                  (r5v4_fator(e->src_rgb) << 16) | (r5v4_fator(e->dst_rgb) << 24));
        r5_reg(f, R5_RB3D_ABLEND, r5v4_eq(e->eq_a) | (r5v4_fator(e->src_a) << 16) | (r5v4_fator(e->dst_a) << 24));
    } else {
        r5_reg(f, R5_RB3D_CBLEND, 0);
        r5_reg(f, R5_RB3D_ABLEND, 0);
    }
    /* caras: frente_ccw ya compensado por la libsgl (su autoprueba mira cómo las ve esta tarjeta) */
    uint32_t cull = (e->cull & 1u ? R5_CULL_FRENTE : 0u) | (e->cull & 2u ? R5_CULL_ATRAS : 0u) | (e->frente_ccw ? 0u : R5_FACE_CW);
    r5_reg(f, R5_SU_CULL_MODE, cull);
    r5_reg(f, R5_SU_POLY_OFFSET_ENABLE, 0);
    /* tijera (inclusiva) */
    int x0 = 0, y0 = 0, x1 = larg, y1 = alt;
    if (e->tij_on) {
        x0 = e->tij[0]; y0 = e->tij[1]; x1 = e->tij[0] + e->tij[2]; y1 = e->tij[1] + e->tij[3];
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > larg) x1 = larg;
        if (y1 > alt) y1 = alt;
        if (x1 <= x0 || y1 <= y0) return -1;   /* nada que dibujar */
    }
    r5_reg(f, R5_SC_SCISSOR0, (uint32_t)x0 | ((uint32_t)y0 << 13));
    r5_reg(f, R5_SC_SCISSOR1, r5_tijera1(x1, y1));
    /* vista: x_w = x_ndc * w/2 + (x + w/2); la fila 0 del recurso es la de abajo de GL, así que y igual */
    int vx = e->vp[0], vy = e->vp[1], vw = e->vp[2], vh = e->vp[3];
    if (vw <= 0 || vh <= 0 || vw > 8192 || vh > 8192 || vx < -8192 || vx > 8192 || vy < -8192 || vy > 8192) return 0;
    r5_reg(f, R5_VAP_VPORT_XSCALE, g3d_float_de_fixo(vw, 1));
    r5_reg(f, R5_VAP_VPORT_XSCALE + 4, g3d_float_de_fixo(2 * vx + vw, 1));
    r5_reg(f, R5_VAP_VPORT_XSCALE + 8, g3d_float_de_fixo(vh, 1));
    r5_reg(f, R5_VAP_VPORT_XSCALE + 12, g3d_float_de_fixo(2 * vy + vh, 1));
    r5_reg(f, R5_VAP_VPORT_XSCALE + 16, e->z_escala);
    r5_reg(f, R5_VAP_VPORT_XSCALE + 20, e->z_trasl);
    r5_reg(f, R5_VAP_VTE_CNTL, R5_VTE_VISTA | R5_VTE_W0);
    r5_reg(f, R5_VAP_CLIP_CNTL, R5_CLIP_ABANICO);
    return 1;
}

/* El destino: color (ARGB8888 lineal) y, si lo hay, Z (16 o 24+8). */
static inline void r5v4_estado_alvo(g3d_fila_t *f, uint32_t cor, uint32_t passo_px, uint32_t z, uint32_t zpasso_px, int zbits)
{
    r5_reg(f, R5_RB3D_COLOROFFSET0, cor);
    r5_reg(f, R5_RB3D_COLORPITCH0, passo_px | R5_COR_ARGB8888);
    if (z) {
        r5_reg(f, R5_ZB_DEPTHOFFSET, z);
        r5_reg(f, R5_ZB_DEPTHPITCH, zpasso_px);
        r5_reg(f, R5_ZB_FORMAT, zbits == 16 ? R5_ZFMT_16 : R5_ZFMT_24_8);
    }
}

/* Lo que v4 deja distinto de lo que v1/v2 esperan (r5_inicio) y su etapa de vértices no vuelve a poner. */
static inline void r5v4_estado_fim(g3d_fila_t *f, uint32_t fpus)
{
    r5_vaciar(f);
    r5_estado_v3_fim(f);
    r5_reg(f, R5_VAP_CNTL, r5_vap_cntl(fpus));
    r5_reg(f, R5_ZB_STENCILREFMASK_BF, 0);
    r5_reg(f, R5_SU_POLY_OFFSET_ENABLE, 0);
    r5_reg(f, R5_RB3D_MASCARA, 0xFu);
    for (uint32_t u = 0; u < G3D4_AMOSTRAS; u++) r5_reg(f, R5_TX_FILTER0_0 + u * 4, 0);
    r5_reg(f, R5_TX_ENABLE, 0);
}

/* ------------------------------------------------------------ los programas de la limpieza */
/* VS: salida 0 = entrada 0; 1 y 2 a cero. FS: el color = constante 0. Sin coordenadas. */
static inline void r5v4_prog_limpar(gpu3d_r5_prog_t *hv, uint32_t pv[12], gpu3d_r5_prog_t *hf, uint32_t pf[6])
{
    for (uint32_t i = 0; i < sizeof *hv; i++) { ((uint8_t *)hv)[i] = 0; ((uint8_t *)hf)[i] = 0; }
    hv->magia = G3D4_R5_MAGIA_VS; hv->versao = G3D4_R5_VERSAO; hv->n = 3; hv->temps = 1; hv->consts = 0; hv->nent = 1; hv->ntc = 0;
    uint32_t in0 = 1u | (0u << 5) | (0u << 13) | (1u << 16) | (2u << 19) | (3u << 22);
    uint32_t z0 = 1u | (4u << 13) | (4u << 16) | (4u << 19) | (4u << 22);
    for (uint32_t s = 0; s < 3; s++) {
        pv[4 * s] = 3u | (2u << 8) | (s << 13) | (0xFu << 20);   /* ADD salida s */
        pv[4 * s + 1] = s ? z0 : in0;
        pv[4 * s + 2] = z0; pv[4 * s + 3] = z0;
    }
    hf->magia = G3D4_R5_MAGIA_FS; hf->versao = G3D4_R5_VERSAO; hf->n = 1; hf->temps = 2; hf->consts = 1; hf->nent = 0; hf->ntc = 0;
    /* MAD salida = c0 * 1 + 0, rgb y alfa, la última */
    pf[0] = 1u | (1u << 2) | (7u << 15) | (1u << 18) | (1u << 8);
    pf[1] = 0x100u | ((1u << 7) << 10) | ((1u << 7) << 20);
    pf[2] = pf[1];
    uint32_t a_rgb = 0u | (0u << 2) | (1u << 5) | (2u << 8), b_um = (6u << 2) | (6u << 5) | (6u << 8), c_zero = (4u << 2) | (4u << 5) | (4u << 8);
    pf[3] = a_rgb | (b_um << 13);
    pf[4] = 0u | ((0u | (3u << 2)) << 12) | ((6u << 2) << 19);
    pf[5] = 0u | (c_zero << 12) | ((4u << 2) << 25);
}

/* un double (sus dos palabras) a los bits del float más próximo por debajo (sin coma flotante): el Z de la limpieza */
static inline uint32_t r5v4_double_float(uint32_t lo, uint32_t hi)
{
    uint32_t s = hi & 0x80000000u;
    int e = (int)((hi >> 20) & 0x7FFu);
    if (e == 0) return s;                              /* 0 (y los subnormales) */
    if (e == 0x7FF) return s | 0x7F800000u | ((hi & 0xFFFFFu) || lo ? 0x400000u : 0u);
    e = e - 1023 + 127;
    if (e >= 255) return s | 0x7F800000u;
    if (e <= 0) return s;
    uint32_t m = ((hi & 0xFFFFFu) << 3) | (lo >> 29);  /* 23 bits */
    return s | ((uint32_t)e << 23) | m;
}

/* ------------------------------------------------------------ los vértices */
/* El vértice j (0 .. ntri*3 - 1) de la lista de triángulos que sale de «modo» con n vértices o índices; devuelve el
 * índice del vértice (o -1 si el índice se sale de nverts). */
static inline uint32_t r5v4_ntri(uint32_t modo, uint32_t n)
{
    if (modo == G3D4_PRIM_TRIANGULOS) return n / 3;
    if (modo == G3D4_PRIM_TIRA || modo == G3D4_PRIM_LEQUE) return n >= 3 ? n - 2 : 0;
    return 0;
}
static inline uint32_t r5v4_pos(uint32_t modo, uint32_t j)
{
    uint32_t t = j / 3, c = j % 3;
    if (modo == G3D4_PRIM_TRIANGULOS) return j;
    if (modo == G3D4_PRIM_LEQUE) return c == 0 ? 0 : t + c;
    /* tira: los impares con los dos primeros cambiados (GL) */
    if (t & 1) return c == 0 ? t + 1 : c == 1 ? t : t + 2;
    return t + c;
}

#endif
