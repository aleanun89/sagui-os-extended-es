// SPDX-License-Identifier: GPL-2.0-or-later
/* imagem_webp.c - lector de WebP de la libsagui (D681).
 *
 * Lee los tres sabores del formato (RFC 9649):
 *   - VP8 con pérdida (RFC 6386): solo cuadros clave, que es lo único que lleva un WebP. Lector
 *     booleano, modos de predicción intra (16x16, 4x4 y croma), coeficientes con sus contextos,
 *     cuantificación por segmentos, WHT + IDCT de 4x4, filtro de bucle simple y normal, y YUV 4:2:0
 *     a RGB con el sobremuestreo «fancy» (el de libwebp), para que salga igual que en un navegador.
 *   - VP8L sin pérdida: códigos de Huffman (simples, normales y meta-códigos por baldosas), LZ77 con
 *     la tabla de distancias en 2D, caché de colores y las cuatro transformadas (predicción, color,
 *     restar verde e índice de paleta, con píxeles empaquetados).
 *   - Contenedor RIFF: «VP8 », «VP8L» y el extendido «VP8X» con canal alfa aparte (ALPH: sin
 *     comprimir o en VP8L, con sus filtros horizontal, vertical y gradiente) y animación (ANMF: se
 *     toma el primer cuadro, colocado en el lienzo).
 *
 * Es código propio contrastado con la especificación y con libwebp (BSD-3) como referencia de
 * comportamiento; las tablas numéricas del VP8 (datos de la especificación) están en
 * imagem_webp_tab.h. Todo en enteros (la libsagui se compila con -mgeneral-regs-only).
 *
 * Salida: imagem_ler_webp mezcla la transparencia con blanco (el contrato de imagem_t);
 * imagem_ler_webp_alfa deja 0xAARRGGBB sin premultiplicar (lo usa el navegador). */
#include "imagem.h"
#include "imagem_webp_tab.h"

#define WEBP_ERRO     IMG_ERRO_CORROMPIDO
#define WEBP_NAO      IMG_ERRO_NAO_SUPORTA

static uint32_t le24(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16; }
static uint32_t le32w(const uint8_t *p) { return le24(p) | (uint32_t)p[3] << 24; }
static int recorta8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

/* =================================================================== VP8 (con pérdida) */

/* Lector booleano (RFC 6386, 7.3): «valor» guarda una ventana de 16 bits; al normalizar se
 * desplaza de golpe los bits que faltan para que el rango vuelva a 128..255. */
typedef struct {
    const uint8_t *p, *fim;
    uint32_t valor, rango;
    int contados;
} vbool_t;

static uint32_t vbool_byte(vbool_t *b) { return b->p < b->fim ? *b->p++ : 0; }

static void vbool_iniciar(vbool_t *b, const uint8_t *p, uint32_t n)
{
    b->p = p; b->fim = p + n;
    b->valor = vbool_byte(b) << 8;
    b->valor |= vbool_byte(b);
    b->rango = 255;
    b->contados = 0;
}

static int vbool_bit(vbool_t *b, int prob)
{
    uint32_t corte = 1 + (((b->rango - 1) * (uint32_t)prob) >> 8);
    uint32_t grande = corte << 8;
    int r;
    if (b->valor >= grande) { r = 1; b->rango -= corte; b->valor -= grande; }
    else { r = 0; b->rango = corte; }
    if (b->rango < 128) {
        int s = __builtin_clz(b->rango) - 24;
        b->rango <<= s;
        b->valor <<= s;
        b->contados += s;
        if (b->contados >= 8) { b->contados -= 8; b->valor |= vbool_byte(b) << b->contados; }
    }
    return r;
}

static uint32_t vbool_valor(vbool_t *b, int bits)
{
    uint32_t v = 0;
    while (bits-- > 0) v |= (uint32_t)vbool_bit(b, 128) << bits;
    return v;
}

static int vbool_com_sinal(vbool_t *b, int bits)
{
    int v = (int)vbool_valor(b, bits);
    return vbool_bit(b, 128) ? -v : v;
}

/* Modos de predicción (el orden de libwebp, que es el de las tablas). */
enum { B_DC = 0, B_TM, B_VE, B_HE, B_RD, B_VR, B_LD, B_VL, B_HD, B_HU,
       DC_SEM_TOPO = 4, DC_SEM_ESQ = 5, DC_SEM_NADA = 6 };

#define BPS 32   /* paso del búfer de trabajo de un macrobloque */
#define Y_OFF (BPS * 1 + 8)
#define U_OFF (Y_OFF + BPS * 16 + BPS)
#define V_OFF (U_OFF + 16)
#define TRAB_TAM (BPS * 17 + BPS * 9)

typedef struct { int y1[2], y2[2], uv[2]; } quant_t;
typedef struct { uint8_t limite, interior, hev, ilevel; } filtro_t;

typedef struct {
    int larg, alt, mbl, mba;
    vbool_t br, part[8];
    int n_part;
    /* segmentos y filtro */
    int usa_seg, atualiza_mapa, delta_abs;
    int seg_quant[4], seg_filtro[4];
    uint8_t seg_prob[3];
    int filtro_simples, filtro_nivel, nitidez, usa_delta_lf;
    int ref_delta[4], modo_delta[4];
    int tipo_filtro;               /* 0 ninguno, 1 simple, 2 normal */
    quant_t q[4];
    filtro_t forca[4][2];          /* [segmento][i4x4] */
    uint8_t prob[4][8][3][11];
    int usa_skip, prob_skip;
    /* contextos */
    uint8_t *intra_t;              /* 4 por macrobloque */
    uint8_t intra_l[4];
    uint8_t *nz_t;                 /* por macrobloque: bits 0-3 Y, 4-5 U, 6-7 V */
    uint8_t *nzdc_t;
    uint8_t nz_l, nzdc_l;
    /* reconstrucción */
    uint8_t trab[TRAB_TAM];
    uint8_t *topo_y, *topo_u, *topo_v;   /* última línea (sin filtrar) de la fila de encima */
    uint8_t *Y, *U, *V;            /* planos (múltiplos de 16) */
    int py, puv;
    filtro_t *finfo;               /* por macrobloque */
} vp8_t;

static const uint8_t bandas[17] = { 0, 1, 2, 3, 6, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 7, 0 };
static const uint8_t zigzag4[16] = { 0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15 };
static const uint8_t cat3[] = { 173, 148, 140, 0 };
static const uint8_t cat4[] = { 176, 155, 140, 135, 0 };
static const uint8_t cat5[] = { 180, 157, 141, 134, 130, 0 };
static const uint8_t cat6[] = { 254, 254, 243, 230, 196, 177, 153, 140, 133, 130, 129, 0 };
static const uint8_t *const cat3456[] = { cat3, cat4, cat5, cat6 };

static int vp8_cabecalho(vp8_t *v, const uint8_t *d, uint32_t n)
{
    if (n < 10) return WEBP_ERRO;
    uint32_t bits = le24(d);
    int chave = !(bits & 1), perfil = (bits >> 1) & 7, mostra = (bits >> 4) & 1;
    uint32_t tam0 = bits >> 5;
    if (!chave || perfil > 3 || !mostra) return WEBP_NAO;
    if (d[3] != 0x9d || d[4] != 0x01 || d[5] != 0x2a) return WEBP_ERRO;
    v->larg = (int)((d[6] | d[7] << 8) & 0x3fff);
    v->alt = (int)((d[8] | d[9] << 8) & 0x3fff);
    if (v->larg <= 0 || v->alt <= 0) return WEBP_ERRO;
    d += 10; n -= 10;
    if (tam0 > n) return WEBP_ERRO;
    vbool_t *br = &v->br;
    vbool_iniciar(br, d, tam0);
    vbool_bit(br, 128);   /* espacio de color */
    vbool_bit(br, 128);   /* tipo de recorte */
    /* segmentos (9.3) */
    v->usa_seg = vbool_bit(br, 128);
    v->delta_abs = 1;
    v->seg_prob[0] = v->seg_prob[1] = v->seg_prob[2] = 255;
    if (v->usa_seg) {
        v->atualiza_mapa = vbool_bit(br, 128);
        if (vbool_bit(br, 128)) {
            v->delta_abs = vbool_bit(br, 128);
            for (int s = 0; s < 4; s++) v->seg_quant[s] = vbool_bit(br, 128) ? vbool_com_sinal(br, 7) : 0;
            for (int s = 0; s < 4; s++) v->seg_filtro[s] = vbool_bit(br, 128) ? vbool_com_sinal(br, 6) : 0;
        }
        if (v->atualiza_mapa)
            for (int s = 0; s < 3; s++) v->seg_prob[s] = vbool_bit(br, 128) ? (uint8_t)vbool_valor(br, 8) : 255;
    }
    /* filtro (9.4) */
    v->filtro_simples = vbool_bit(br, 128);
    v->filtro_nivel = (int)vbool_valor(br, 6);
    v->nitidez = (int)vbool_valor(br, 3);
    v->usa_delta_lf = vbool_bit(br, 128);
    if (v->usa_delta_lf && vbool_bit(br, 128)) {
        for (int i = 0; i < 4; i++) if (vbool_bit(br, 128)) v->ref_delta[i] = vbool_com_sinal(br, 6);
        for (int i = 0; i < 4; i++) if (vbool_bit(br, 128)) v->modo_delta[i] = vbool_com_sinal(br, 6);
    }
    v->tipo_filtro = v->filtro_nivel == 0 ? 0 : v->filtro_simples ? 1 : 2;
    /* particiones de coeficientes (9.5) */
    const uint8_t *pd = d + tam0;
    uint32_t resto = n - tam0;
    v->n_part = 1 << vbool_valor(br, 2);
    uint32_t ult = (uint32_t)v->n_part - 1;
    if (resto < 3 * ult) return WEBP_ERRO;
    const uint8_t *ini = pd + 3 * ult;
    uint32_t sobra = resto - 3 * ult;
    for (uint32_t p = 0; p < ult; p++) {
        uint32_t t = le24(pd + 3 * p);
        if (t > sobra) t = sobra;
        vbool_iniciar(&v->part[p], ini, t);
        ini += t; sobra -= t;
    }
    vbool_iniciar(&v->part[ult], ini, sobra);
    /* cuantificación (9.6) */
    int base = (int)vbool_valor(br, 7);
    int dy1dc = vbool_bit(br, 128) ? vbool_com_sinal(br, 4) : 0;
    int dy2dc = vbool_bit(br, 128) ? vbool_com_sinal(br, 4) : 0;
    int dy2ac = vbool_bit(br, 128) ? vbool_com_sinal(br, 4) : 0;
    int duvdc = vbool_bit(br, 128) ? vbool_com_sinal(br, 4) : 0;
    int duvac = vbool_bit(br, 128) ? vbool_com_sinal(br, 4) : 0;
    for (int s = 0; s < 4; s++) {
        int q;
        if (v->usa_seg) { q = v->seg_quant[s]; if (!v->delta_abs) q += base; }
        else if (s > 0) { v->q[s] = v->q[0]; continue; }
        else q = base;
#define QI(x, m) ((x) < 0 ? 0 : (x) > (m) ? (m) : (x))
        quant_t *m = &v->q[s];
        m->y1[0] = vp8_dc_q[QI(q + dy1dc, 127)];
        m->y1[1] = vp8_ac_q[QI(q, 127)];
        m->y2[0] = vp8_dc_q[QI(q + dy2dc, 127)] * 2;
        m->y2[1] = (vp8_ac_q[QI(q + dy2ac, 127)] * 101581) >> 16;   /* x * 155 / 100 */
        if (m->y2[1] < 8) m->y2[1] = 8;
        m->uv[0] = vp8_dc_q[QI(q + duvdc, 117)];
        m->uv[1] = vp8_ac_q[QI(q + duvac, 127)];
#undef QI
    }
    vbool_bit(br, 128);   /* refresh_entropy_probs: da igual en un solo cuadro */
    /* probabilidades de los coeficientes (13.4) */
    for (int t = 0; t < 4; t++)
        for (int b = 0; b < 8; b++)
            for (int c = 0; c < 3; c++)
                for (int p = 0; p < 11; p++)
                    v->prob[t][b][c][p] = vbool_bit(br, vp8_coef_upd[t][b][c][p]) ? (uint8_t)vbool_valor(br, 8)
                                                                                   : vp8_coef_prob0[t][b][c][p];
    v->usa_skip = vbool_bit(br, 128);
    if (v->usa_skip) v->prob_skip = (int)vbool_valor(br, 8);
    /* fuerza del filtro por segmento y modo */
    if (v->tipo_filtro > 0) {
        for (int s = 0; s < 4; s++) {
            int base_n;
            if (v->usa_seg) { base_n = v->seg_filtro[s]; if (!v->delta_abs) base_n += v->filtro_nivel; }
            else base_n = v->filtro_nivel;
            for (int i4 = 0; i4 <= 1; i4++) {
                filtro_t *f = &v->forca[s][i4];
                int nivel = base_n;
                if (v->usa_delta_lf) { nivel += v->ref_delta[0]; if (i4) nivel += v->modo_delta[0]; }
                nivel = nivel < 0 ? 0 : nivel > 63 ? 63 : nivel;
                if (nivel > 0) {
                    int il = nivel;
                    if (v->nitidez > 0) {
                        il >>= v->nitidez > 4 ? 2 : 1;
                        if (il > 9 - v->nitidez) il = 9 - v->nitidez;
                    }
                    if (il < 1) il = 1;
                    f->ilevel = (uint8_t)il;
                    f->limite = (uint8_t)(2 * nivel + il);
                    f->hev = nivel >= 40 ? 2 : nivel >= 15 ? 1 : 0;
                } else f->limite = 0;
                f->interior = (uint8_t)i4;
            }
        }
    }
    return 0;
}

/* Valores grandes de un coeficiente (13.2). */
static int coef_grande(vbool_t *b, const uint8_t *p)
{
    int v;
    if (!vbool_bit(b, p[3])) {
        if (!vbool_bit(b, p[4])) v = 2;
        else v = 3 + vbool_bit(b, p[5]);
    } else if (!vbool_bit(b, p[6])) {
        if (!vbool_bit(b, p[7])) v = 5 + vbool_bit(b, 159);
        else { v = 7 + 2 * vbool_bit(b, 165); v += vbool_bit(b, 145); }
    } else {
        int b1 = vbool_bit(b, p[8]);
        int b0 = vbool_bit(b, p[9 + b1]);
        int cat = 2 * b1 + b0;
        v = 0;
        for (const uint8_t *t = cat3456[cat]; *t; t++) v += v + vbool_bit(b, *t);
        v += 3 + (8 << cat);
    }
    return v;
}

/* Los coeficientes de un bloque de 4x4 (ya descuantificados, en orden natural). Devuelve la
 * posición del último distinto de cero más uno (o «primeiro» si no hay ninguno). */
static int coeficientes(vbool_t *b, uint8_t (*prob)[3][11], int ctx, const int *dq, int n, int16_t *saida)
{
    const uint8_t *p = prob[bandas[n]][ctx];
    for (; n < 16; n++) {
        if (!vbool_bit(b, p[0])) return n;
        while (!vbool_bit(b, p[1])) {
            if (++n == 16) return 16;
            p = prob[bandas[n]][0];
        }
        int v;
        if (!vbool_bit(b, p[2])) { v = 1; p = prob[bandas[n + 1]][1]; }
        else { v = coef_grande(b, p); p = prob[bandas[n + 1]][2]; }
        if (vbool_bit(b, 128)) v = -v;
        saida[zigzag4[n]] = (int16_t)(v * dq[n > 0]);
    }
    return 16;
}

/* Transformada de Walsh-Hadamard inversa (14.3): reparte los DC de los 16 bloques de luma. */
static void wht_inversa(const int16_t *in, int16_t *out)
{
    int tmp[16];
    for (int i = 0; i < 4; i++) {
        int a0 = in[0 + i] + in[12 + i], a1 = in[4 + i] + in[8 + i];
        int a2 = in[4 + i] - in[8 + i], a3 = in[0 + i] - in[12 + i];
        tmp[0 + i] = a0 + a1; tmp[8 + i] = a0 - a1;
        tmp[4 + i] = a3 + a2; tmp[12 + i] = a3 - a2;
    }
    for (int i = 0; i < 4; i++) {
        int dc = tmp[0 + i * 4] + 3;
        int a0 = dc + tmp[3 + i * 4], a1 = tmp[1 + i * 4] + tmp[2 + i * 4];
        int a2 = tmp[1 + i * 4] - tmp[2 + i * 4], a3 = dc - tmp[3 + i * 4];
        out[0] = (int16_t)((a0 + a1) >> 3);
        out[16] = (int16_t)((a3 + a2) >> 3);
        out[32] = (int16_t)((a0 - a1) >> 3);
        out[48] = (int16_t)((a3 - a2) >> 3);
        out += 64;
    }
}

/* En 64 bits: con datos dañados los intermedios pueden pasar de 2^31 (multiplicar 32x32->64 es una
 * sola instrucción en i386). */
#define MUL1(a) ((int)(((int64_t)(a) * 20091) >> 16) + (a))
#define MUL2(a) ((int)(((int64_t)(a) * 35468) >> 16))

/* IDCT entera de 4x4 (14.4) sumada a la predicción que ya está en dst. */
static void idct4_somar(const int16_t *in, uint8_t *dst)
{
    int C[16], *tmp = C;
    for (int i = 0; i < 4; i++) {
        int a = in[0] + in[8], b = in[0] - in[8];
        int c = MUL2(in[4]) - MUL1(in[12]);
        int d = MUL1(in[4]) + MUL2(in[12]);
        tmp[0] = a + d; tmp[1] = b + c; tmp[2] = b - c; tmp[3] = a - d;
        tmp += 4; in++;
    }
    tmp = C;
    for (int i = 0; i < 4; i++) {
        int dc = tmp[0] + 4;
        int a = dc + tmp[8], b = dc - tmp[8];
        int c = MUL2(tmp[4]) - MUL1(tmp[12]);
        int d = MUL1(tmp[4]) + MUL2(tmp[12]);
        dst[0] = (uint8_t)recorta8(dst[0] + ((a + d) >> 3));
        dst[1] = (uint8_t)recorta8(dst[1] + ((b + c) >> 3));
        dst[2] = (uint8_t)recorta8(dst[2] + ((b - c) >> 3));
        dst[3] = (uint8_t)recorta8(dst[3] + ((a - d) >> 3));
        tmp++; dst += BPS;
    }
}

static void bloco_somar(const int16_t *c, uint8_t *dst)
{
    bool ac = false;
    for (int i = 1; i < 16; i++) if (c[i]) { ac = true; break; }
    if (ac) { idct4_somar(c, dst); return; }
    if (!c[0]) return;
    int dc = (c[0] + 4) >> 3;
    for (int y = 0; y < 4; y++, dst += BPS)
        for (int x = 0; x < 4; x++) dst[x] = (uint8_t)recorta8(dst[x] + dc);
}

/* ---- predicción intra (12) ---- */
#define AVG3(a, b, c) ((uint8_t)(((a) + 2 * (b) + (c) + 2) >> 2))
#define AVG2(a, b) ((uint8_t)(((a) + (b) + 1) >> 1))
#define DST(x, y) dst[(x) + (y) * BPS]

static void tm_pred(uint8_t *dst, int tam)
{
    const uint8_t *topo = dst - BPS;
    int tl = topo[-1];
    for (int y = 0; y < tam; y++, dst += BPS) {
        int e = dst[-1] - tl;
        for (int x = 0; x < tam; x++) dst[x] = (uint8_t)recorta8(topo[x] + e);
    }
}

static void preencher(uint8_t *dst, int v, int tam)
{
    for (int y = 0; y < tam; y++) memset(dst + y * BPS, v, (size_t)tam);
}

/* 16x16 y 8x8 (croma): DC (con sus variantes de borde), TM, VE, HE. */
static void pred_grande(uint8_t *dst, int modo, int tam)
{
    int lg = tam == 16 ? 4 : 3;
    switch (modo) {
    case B_DC: {
        int s = tam;
        for (int j = 0; j < tam; j++) s += dst[-1 + j * BPS] + dst[j - BPS];
        preencher(dst, s >> (lg + 1), tam);
        break;
    }
    case DC_SEM_TOPO: {
        int s = tam >> 1;
        for (int j = 0; j < tam; j++) s += dst[-1 + j * BPS];
        preencher(dst, s >> lg, tam);
        break;
    }
    case DC_SEM_ESQ: {
        int s = tam >> 1;
        for (int j = 0; j < tam; j++) s += dst[j - BPS];
        preencher(dst, s >> lg, tam);
        break;
    }
    case DC_SEM_NADA: preencher(dst, 0x80, tam); break;
    case B_TM: tm_pred(dst, tam); break;
    case B_VE: for (int j = 0; j < tam; j++) memcpy(dst + j * BPS, dst - BPS, (size_t)tam); break;
    case B_HE: for (int j = 0; j < tam; j++) memset(dst + j * BPS, dst[-1 + j * BPS], (size_t)tam); break;
    }
}

static void pred4(uint8_t *dst, int modo)
{
    const uint8_t *t = dst - BPS;
    int I = dst[-1], J = dst[-1 + BPS], K = dst[-1 + 2 * BPS], L = dst[-1 + 3 * BPS], X = t[-1];
    int A = t[0], B = t[1], C = t[2], D = t[3], E = t[4], F = t[5], G = t[6], H = t[7];
    switch (modo) {
    case B_DC: {
        int s = 4;
        for (int i = 0; i < 4; i++) s += t[i] + dst[-1 + i * BPS];
        preencher(dst, s >> 3, 4);
        break;
    }
    case B_TM: tm_pred(dst, 4); break;
    case B_VE: {
        uint8_t v[4] = { AVG3(X, A, B), AVG3(A, B, C), AVG3(B, C, D), AVG3(C, D, E) };
        for (int i = 0; i < 4; i++) memcpy(dst + i * BPS, v, 4);
        break;
    }
    case B_HE: {
        memset(dst, AVG3(X, I, J), 4);
        memset(dst + BPS, AVG3(I, J, K), 4);
        memset(dst + 2 * BPS, AVG3(J, K, L), 4);
        memset(dst + 3 * BPS, AVG3(K, L, L), 4);
        break;
    }
    case B_RD:
        DST(0, 3) = AVG3(J, K, L);
        DST(1, 3) = DST(0, 2) = AVG3(I, J, K);
        DST(2, 3) = DST(1, 2) = DST(0, 1) = AVG3(X, I, J);
        DST(3, 3) = DST(2, 2) = DST(1, 1) = DST(0, 0) = AVG3(A, X, I);
        DST(3, 2) = DST(2, 1) = DST(1, 0) = AVG3(B, A, X);
        DST(3, 1) = DST(2, 0) = AVG3(C, B, A);
        DST(3, 0) = AVG3(D, C, B);
        break;
    case B_LD:
        DST(0, 0) = AVG3(A, B, C);
        DST(1, 0) = DST(0, 1) = AVG3(B, C, D);
        DST(2, 0) = DST(1, 1) = DST(0, 2) = AVG3(C, D, E);
        DST(3, 0) = DST(2, 1) = DST(1, 2) = DST(0, 3) = AVG3(D, E, F);
        DST(3, 1) = DST(2, 2) = DST(1, 3) = AVG3(E, F, G);
        DST(3, 2) = DST(2, 3) = AVG3(F, G, H);
        DST(3, 3) = AVG3(G, H, H);
        break;
    case B_VR:
        DST(0, 0) = DST(1, 2) = AVG2(X, A);
        DST(1, 0) = DST(2, 2) = AVG2(A, B);
        DST(2, 0) = DST(3, 2) = AVG2(B, C);
        DST(3, 0) = AVG2(C, D);
        DST(0, 3) = AVG3(K, J, I);
        DST(0, 2) = AVG3(J, I, X);
        DST(0, 1) = DST(1, 3) = AVG3(I, X, A);
        DST(1, 1) = DST(2, 3) = AVG3(X, A, B);
        DST(2, 1) = DST(3, 3) = AVG3(A, B, C);
        DST(3, 1) = AVG3(B, C, D);
        break;
    case B_VL:
        DST(0, 0) = AVG2(A, B);
        DST(1, 0) = DST(0, 2) = AVG2(B, C);
        DST(2, 0) = DST(1, 2) = AVG2(C, D);
        DST(3, 0) = DST(2, 2) = AVG2(D, E);
        DST(0, 1) = AVG3(A, B, C);
        DST(1, 1) = DST(0, 3) = AVG3(B, C, D);
        DST(2, 1) = DST(1, 3) = AVG3(C, D, E);
        DST(3, 1) = DST(2, 3) = AVG3(D, E, F);
        DST(3, 2) = AVG3(E, F, G);
        DST(3, 3) = AVG3(F, G, H);
        break;
    case B_HU:
        DST(0, 0) = AVG2(I, J);
        DST(2, 0) = DST(0, 1) = AVG2(J, K);
        DST(2, 1) = DST(0, 2) = AVG2(K, L);
        DST(1, 0) = AVG3(I, J, K);
        DST(3, 0) = DST(1, 1) = AVG3(J, K, L);
        DST(3, 1) = DST(1, 2) = AVG3(K, L, L);
        DST(3, 2) = DST(2, 2) = DST(0, 3) = DST(1, 3) = DST(2, 3) = DST(3, 3) = (uint8_t)L;
        break;
    case B_HD:
        DST(0, 0) = DST(2, 1) = AVG2(I, X);
        DST(0, 1) = DST(2, 2) = AVG2(J, I);
        DST(0, 2) = DST(2, 3) = AVG2(K, J);
        DST(0, 3) = AVG2(L, K);
        DST(3, 0) = AVG3(A, B, C);
        DST(2, 0) = AVG3(X, A, B);
        DST(1, 0) = DST(3, 1) = AVG3(I, X, A);
        DST(1, 1) = DST(3, 2) = AVG3(J, I, X);
        DST(1, 2) = DST(3, 3) = AVG3(K, J, I);
        DST(1, 3) = AVG3(L, K, J);
        break;
    }
}
#undef DST

static int modo_borda(int mbx, int mby, int modo)
{
    if (modo != B_DC) return modo;
    if (mbx == 0) return mby == 0 ? DC_SEM_NADA : DC_SEM_ESQ;
    return mby == 0 ? DC_SEM_TOPO : B_DC;
}

/* Decodifica y reconstruye un macrobloque. */
static int vp8_macrobloco(vp8_t *v, int mbx, int mby, vbool_t *tb)
{
    vbool_t *br = &v->br;
    int seg = 0;
    if (v->atualiza_mapa)
        seg = !vbool_bit(br, v->seg_prob[0]) ? vbool_bit(br, v->seg_prob[1]) : vbool_bit(br, v->seg_prob[2]) + 2;
    int skip = v->usa_skip ? vbool_bit(br, v->prob_skip) : 0;
    int i4 = !vbool_bit(br, 145);
    uint8_t modos[16];
    uint8_t *topo = v->intra_t + 4 * mbx, *esq = v->intra_l;
    if (!i4) {
        int ym = vbool_bit(br, 156) ? (vbool_bit(br, 128) ? B_TM : B_HE) : (vbool_bit(br, 163) ? B_VE : B_DC);
        modos[0] = (uint8_t)ym;
        memset(topo, ym, 4);
        memset(esq, ym, 4);
    } else {
        for (int y = 0; y < 4; y++) {
            int ym = esq[y];
            for (int x = 0; x < 4; x++) {
                const uint8_t *p = vp8_bmodo_prob[topo[x]][ym];
                ym = !vbool_bit(br, p[0]) ? B_DC :
                     !vbool_bit(br, p[1]) ? B_TM :
                     !vbool_bit(br, p[2]) ? B_VE :
                     !vbool_bit(br, p[3]) ? (!vbool_bit(br, p[4]) ? B_HE : (!vbool_bit(br, p[5]) ? B_RD : B_VR)) :
                     (!vbool_bit(br, p[6]) ? B_LD : (!vbool_bit(br, p[7]) ? B_VL : (!vbool_bit(br, p[8]) ? B_HD : B_HU)));
                topo[x] = (uint8_t)ym;
                modos[y * 4 + x] = (uint8_t)ym;
            }
            esq[y] = (uint8_t)ym;
        }
    }
    int uvm = !vbool_bit(br, 142) ? B_DC : !vbool_bit(br, 114) ? B_VE : vbool_bit(br, 183) ? B_TM : B_HE;

    /* ---- coeficientes ---- */
    int16_t coef[384];
    memset(coef, 0, sizeof coef);
    const quant_t *q = &v->q[seg];
    if (!skip) {
        uint8_t tnz = v->nz_t[mbx], lnz = v->nz_l;
        int primeiro;
        uint8_t (*pac)[3][11];
        if (!i4) {
            int16_t dc[16];
            memset(dc, 0, sizeof dc);
            int ctx = v->nzdc_t[mbx] + v->nzdc_l;
            int nz = coeficientes(tb, v->prob[1], ctx, q->y2, 0, dc);
            v->nzdc_t[mbx] = v->nzdc_l = nz > 0;
            wht_inversa(dc, coef);
            primeiro = 1;
            pac = v->prob[0];
        } else {
            primeiro = 0;
            pac = v->prob[3];
        }
        uint8_t nt = 0, nl = 0;
        for (int y = 0; y < 4; y++) {
            int l = (lnz >> y) & 1;
            for (int x = 0; x < 4; x++) {
                int t = (tnz >> x) & 1;
                if (y > 0) t = (nt >> x) & 1;
                int nz = coeficientes(tb, pac, l + t, q->y1, primeiro, coef + (y * 4 + x) * 16);
                l = nz > primeiro;
                nt = (uint8_t)((nt & ~(1 << x)) | (l << x));
            }
            nl |= (uint8_t)(l << y);
        }
        uint8_t ntop = nt & 15, nleft = nl & 15;
        for (int ch = 0; ch < 2; ch++) {
            int sh = 4 + ch * 2;
            uint8_t ct = (uint8_t)((tnz >> sh) & 3), cl = (uint8_t)((lnz >> sh) & 3);
            uint8_t ctn = 0, cln = 0;
            for (int y = 0; y < 2; y++) {
                int l = (cl >> y) & 1;
                for (int x = 0; x < 2; x++) {
                    int t = y == 0 ? (ct >> x) & 1 : (ctn >> x) & 1;
                    int nz = coeficientes(tb, v->prob[2], l + t, q->uv, 0, coef + 256 + ch * 64 + (y * 2 + x) * 16);
                    l = nz > 0;
                    ctn = (uint8_t)((ctn & ~(1 << x)) | (l << x));
                }
                cln |= (uint8_t)(l << y);
            }
            ntop |= (uint8_t)(ctn << sh);
            nleft |= (uint8_t)(cln << sh);
        }
        v->nz_t[mbx] = ntop;
        v->nz_l = nleft;
        skip = 1;
        for (int i = 0; i < 384; i++) if (coef[i]) { skip = 0; break; }
    } else {
        v->nz_t[mbx] = 0; v->nz_l = 0;
        if (!i4) { v->nzdc_t[mbx] = 0; v->nzdc_l = 0; }
    }
    if (v->tipo_filtro > 0) {
        filtro_t f = v->forca[seg][i4];
        f.interior |= (uint8_t)!skip;
        v->finfo[mby * v->mbl + mbx] = f;
    }

    /* ---- reconstrucción (como libwebp: búfer de trabajo con los bordes) ---- */
    uint8_t *yd = v->trab + Y_OFF, *ud = v->trab + U_OFF, *vd = v->trab + V_OFF;
    if (mbx == 0) {
        for (int j = 0; j < 16; j++) yd[j * BPS - 1] = 129;
        for (int j = 0; j < 8; j++) { ud[j * BPS - 1] = 129; vd[j * BPS - 1] = 129; }
        if (mby > 0) yd[-1 - BPS] = ud[-1 - BPS] = vd[-1 - BPS] = 129;
        else {
            memset(yd - BPS - 1, 127, 16 + 4 + 1);
            memset(ud - BPS - 1, 127, 8 + 1);
            memset(vd - BPS - 1, 127, 8 + 1);
        }
    } else {
        for (int j = -1; j < 16; j++) memcpy(yd + j * BPS - 4, yd + j * BPS + 12, 4);
        for (int j = -1; j < 8; j++) { memcpy(ud + j * BPS - 4, ud + j * BPS + 4, 4); memcpy(vd + j * BPS - 4, vd + j * BPS + 4, 4); }
    }
    if (mby > 0) {
        memcpy(yd - BPS, v->topo_y + mbx * 16, 16);
        memcpy(ud - BPS, v->topo_u + mbx * 8, 8);
        memcpy(vd - BPS, v->topo_v + mbx * 8, 8);
    }
    if (i4) {
        uint8_t *tr = yd - BPS + 16;
        if (mby > 0) {
            if (mbx >= v->mbl - 1) memset(tr, v->topo_y[mbx * 16 + 15], 4);
            else memcpy(tr, v->topo_y + (mbx + 1) * 16, 4);
        }
        for (int k = 1; k <= 3; k++) memcpy(tr + k * 4 * BPS, tr, 4);
        for (int n = 0; n < 16; n++) {
            uint8_t *dst = yd + (n & 3) * 4 + (n >> 2) * 4 * BPS;
            pred4(dst, modos[n]);
            bloco_somar(coef + n * 16, dst);
        }
    } else {
        pred_grande(yd, modo_borda(mbx, mby, modos[0]), 16);
        for (int n = 0; n < 16; n++) bloco_somar(coef + n * 16, yd + (n & 3) * 4 + (n >> 2) * 4 * BPS);
    }
    int um = modo_borda(mbx, mby, uvm);
    pred_grande(ud, um, 8);
    pred_grande(vd, um, 8);
    for (int n = 0; n < 4; n++) {
        bloco_somar(coef + 256 + n * 16, ud + (n & 1) * 4 + (n >> 1) * 4 * BPS);
        bloco_somar(coef + 320 + n * 16, vd + (n & 1) * 4 + (n >> 1) * 4 * BPS);
    }
    memcpy(v->topo_y + mbx * 16, yd + 15 * BPS, 16);
    memcpy(v->topo_u + mbx * 8, ud + 7 * BPS, 8);
    memcpy(v->topo_v + mbx * 8, vd + 7 * BPS, 8);
    for (int j = 0; j < 16; j++) memcpy(v->Y + (size_t)(mby * 16 + j) * v->py + mbx * 16, yd + j * BPS, 16);
    for (int j = 0; j < 8; j++) {
        memcpy(v->U + (size_t)(mby * 8 + j) * v->puv + mbx * 8, ud + j * BPS, 8);
        memcpy(v->V + (size_t)(mby * 8 + j) * v->puv + mbx * 8, vd + j * BPS, 8);
    }
    return 0;
}

/* ---- filtro de bucle (15) ---- */
static int abs_i(int v) { return v < 0 ? -v : v; }
static int sclip1(int v) { return v < -128 ? -128 : v > 127 ? 127 : v; }   /* [-1020,1020] -> [-128,127] */
static int sclip2(int v) { return v < -16 ? -16 : v > 15 ? 15 : v; }      /* [-112,112] -> [-16,15] */

static void filtro2(uint8_t *p, int s)
{
    int p1 = p[-2 * s], p0 = p[-s], q0 = p[0], q1 = p[s];
    int a = 3 * (q0 - p0) + sclip1(p1 - q1);
    int a1 = sclip2((a + 4) >> 3), a2 = sclip2((a + 3) >> 3);
    p[-s] = (uint8_t)recorta8(p0 + a2);
    p[0] = (uint8_t)recorta8(q0 - a1);
}

static void filtro4(uint8_t *p, int s)
{
    int p1 = p[-2 * s], p0 = p[-s], q0 = p[0], q1 = p[s];
    int a = 3 * (q0 - p0);
    int a1 = sclip2((a + 4) >> 3), a2 = sclip2((a + 3) >> 3), a3 = (a1 + 1) >> 1;
    p[-2 * s] = (uint8_t)recorta8(p1 + a3);
    p[-s] = (uint8_t)recorta8(p0 + a2);
    p[0] = (uint8_t)recorta8(q0 - a1);
    p[s] = (uint8_t)recorta8(q1 - a3);
}

static void filtro6(uint8_t *p, int s)
{
    int p2 = p[-3 * s], p1 = p[-2 * s], p0 = p[-s], q0 = p[0], q1 = p[s], q2 = p[2 * s];
    int a = sclip1(3 * (q0 - p0) + sclip1(p1 - q1));
    int a1 = (27 * a + 63) >> 7, a2 = (18 * a + 63) >> 7, a3 = (9 * a + 63) >> 7;
    p[-3 * s] = (uint8_t)recorta8(p2 + a3);
    p[-2 * s] = (uint8_t)recorta8(p1 + a2);
    p[-s] = (uint8_t)recorta8(p0 + a1);
    p[0] = (uint8_t)recorta8(q0 - a1);
    p[s] = (uint8_t)recorta8(q1 - a2);
    p[2 * s] = (uint8_t)recorta8(q2 - a3);
}

static int hev(const uint8_t *p, int s, int t)
{
    return abs_i(p[-2 * s] - p[-s]) > t || abs_i(p[s] - p[0]) > t;
}

static int precisa(const uint8_t *p, int s, int t)
{
    return 4 * abs_i(p[-s] - p[0]) + abs_i(p[-2 * s] - p[s]) <= t;
}

static int precisa2(const uint8_t *p, int s, int t, int it)
{
    int p3 = p[-4 * s], p2 = p[-3 * s], p1 = p[-2 * s], p0 = p[-s], q0 = p[0], q1 = p[s], q2 = p[2 * s], q3 = p[3 * s];
    if (4 * abs_i(p0 - q0) + abs_i(p1 - q1) > t) return 0;
    return abs_i(p3 - p2) <= it && abs_i(p2 - p1) <= it && abs_i(p1 - p0) <= it &&
           abs_i(q3 - q2) <= it && abs_i(q2 - q1) <= it && abs_i(q1 - q0) <= it;
}

/* hs = paso a través del borde; vs = paso a lo largo. borda: 6 (borde de macrobloque) o 4 (interior). */
static void filtro_laco(uint8_t *p, int hs, int vs, int tam, int lim, int il, int ht, int borda)
{
    int t2 = 2 * lim + 1;
    while (tam-- > 0) {
        if (precisa2(p, hs, t2, il)) {
            if (hev(p, hs, ht)) filtro2(p, hs);
            else if (borda == 6) filtro6(p, hs);
            else filtro4(p, hs);
        }
        p += vs;
    }
}

static void filtro_simples(uint8_t *p, int hs, int vs, int lim)
{
    int t2 = 2 * lim + 1;
    for (int i = 0; i < 16; i++, p += vs) if (precisa(p, hs, t2)) filtro2(p, hs);
}

/* D684: con SSE2 si la CPU lo tiene (mismos píxeles). */
static void filtro_laco_x(bool simd, uint8_t *p, int hs, int vs, int tam, int lim, int il, int ht, int borda)
{
    if (simd) imagem_webp_filtro_sse2(p, hs, vs, tam, lim, il, ht, borda);
    else filtro_laco(p, hs, vs, tam, lim, il, ht, borda);
}

static void vp8_filtrar(vp8_t *v)
{
    bool simd = imagem_simd_ativo();   /* D684 */
    for (int mby = 0; mby < v->mba; mby++)
        for (int mbx = 0; mbx < v->mbl; mbx++) {
            const filtro_t *f = &v->finfo[mby * v->mbl + mbx];
            int lim = f->limite;
            if (!lim) continue;
            int py = v->py, puv = v->puv;
            uint8_t *y = v->Y + (size_t)mby * 16 * py + mbx * 16;
            if (v->tipo_filtro == 1) {
                if (mbx > 0) filtro_simples(y, 1, py, lim + 4);
                if (f->interior) for (int k = 4; k < 16; k += 4) filtro_simples(y + k, 1, py, lim);
                if (mby > 0) filtro_simples(y, py, 1, lim + 4);
                if (f->interior) for (int k = 4; k < 16; k += 4) filtro_simples(y + k * py, py, 1, lim);
            } else {
                uint8_t *u = v->U + (size_t)mby * 8 * puv + mbx * 8, *w = v->V + (size_t)mby * 8 * puv + mbx * 8;
                int il = f->ilevel, ht = f->hev;
                if (mbx > 0) {
                    filtro_laco_x(simd, y, 1, py, 16, lim + 4, il, ht, 6);
                    filtro_laco_x(simd, u, 1, puv, 8, lim + 4, il, ht, 6);
                    filtro_laco_x(simd, w, 1, puv, 8, lim + 4, il, ht, 6);
                }
                if (f->interior) {
                    for (int k = 4; k < 16; k += 4) filtro_laco_x(simd, y + k, 1, py, 16, lim, il, ht, 4);
                    filtro_laco_x(simd, u + 4, 1, puv, 8, lim, il, ht, 4);
                    filtro_laco_x(simd, w + 4, 1, puv, 8, lim, il, ht, 4);
                }
                if (mby > 0) {
                    filtro_laco_x(simd, y, py, 1, 16, lim + 4, il, ht, 6);
                    filtro_laco_x(simd, u, puv, 1, 8, lim + 4, il, ht, 6);
                    filtro_laco_x(simd, w, puv, 1, 8, lim + 4, il, ht, 6);
                }
                if (f->interior) {
                    for (int k = 4; k < 16; k += 4) filtro_laco_x(simd, y + k * py, py, 1, 16, lim, il, ht, 4);
                    filtro_laco_x(simd, u + 4 * puv, puv, 1, 8, lim, il, ht, 4);
                    filtro_laco_x(simd, w + 4 * puv, puv, 1, 8, lim, il, ht, 4);
                }
            }
        }
}

/* ---- YUV -> RGB (los coeficientes de libwebp: BT.601 de rango limitado, 14 bits) ---- */
static int mult_hi(int v, int c) { return (v * c) >> 8; }
static int clip_yuv(int v) { return (v & ~16383) == 0 ? v >> 6 : v < 0 ? 0 : 255; }

static uint32_t yuv_rgb(int y, int u, int v)
{
    int r = clip_yuv(mult_hi(y, 19077) + mult_hi(v, 26149) - 14234);
    int g = clip_yuv(mult_hi(y, 19077) - mult_hi(u, 6419) - mult_hi(v, 13320) + 8708);
    int b = clip_yuv(mult_hi(y, 19077) + mult_hi(u, 33050) - 17685);
    return 0xFF000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
}

/* Un par de líneas con el sobremuestreo «fancy» (9-3-3-1) de la croma. */
static void sobremostrar(const uint8_t *ty, const uint8_t *by, const uint8_t *tu, const uint8_t *tv,
                         const uint8_t *cu, const uint8_t *cv, uint32_t *td, uint32_t *bd, int len)
{
#define UV(u, v) ((uint32_t)(u) | ((uint32_t)(v) << 16))
    int ult = (len - 1) >> 1;
    uint32_t tl = UV(tu[0], tv[0]), l = UV(cu[0], cv[0]);
    { uint32_t uv0 = (3 * tl + l + 0x00020002u) >> 2; td[0] = yuv_rgb(ty[0], (int)(uv0 & 0xff), (int)(uv0 >> 16)); }
    if (by) { uint32_t uv0 = (3 * l + tl + 0x00020002u) >> 2; bd[0] = yuv_rgb(by[0], (int)(uv0 & 0xff), (int)(uv0 >> 16)); }
    for (int x = 1; x <= ult; x++) {
        uint32_t t = UV(tu[x], tv[x]), uv = UV(cu[x], cv[x]);
        uint32_t avg = tl + t + l + uv + 0x00080008u;
        uint32_t d12 = (avg + 2 * (t + l)) >> 3, d03 = (avg + 2 * (tl + uv)) >> 3;
        uint32_t a = (d12 + tl) >> 1, b = (d03 + t) >> 1;
        td[2 * x - 1] = yuv_rgb(ty[2 * x - 1], (int)(a & 0xff), (int)(a >> 16));
        td[2 * x] = yuv_rgb(ty[2 * x], (int)(b & 0xff), (int)(b >> 16));
        if (by) {
            a = (d03 + l) >> 1; b = (d12 + uv) >> 1;
            bd[2 * x - 1] = yuv_rgb(by[2 * x - 1], (int)(a & 0xff), (int)(a >> 16));
            bd[2 * x] = yuv_rgb(by[2 * x], (int)(b & 0xff), (int)(b >> 16));
        }
        tl = t; l = uv;
    }
    if (!(len & 1)) {
        uint32_t uv0 = (3 * tl + l + 0x00020002u) >> 2;
        td[len - 1] = yuv_rgb(ty[len - 1], (int)(uv0 & 0xff), (int)(uv0 >> 16));
        if (by) { uv0 = (3 * l + tl + 0x00020002u) >> 2; bd[len - 1] = yuv_rgb(by[len - 1], (int)(uv0 & 0xff), (int)(uv0 >> 16)); }
    }
#undef UV
}

static void vp8_liberar(vp8_t *v)
{
    libera(v->intra_t); libera(v->nz_t); libera(v->nzdc_t);
    libera(v->topo_y); libera(v->topo_u); libera(v->topo_v);
    libera(v->Y); libera(v->U); libera(v->V); libera(v->finfo);
}

/* VP8 -> ARGB (opaco) en px (larg*alt, ya reservado por quien llama tras vp8_dimensoes). */
static int vp8_decodificar(const uint8_t *d, uint32_t n, uint32_t **saida, int *pl, int *pa)
{
    vp8_t *v = aloca_zerado(sizeof(vp8_t));
    if (!v) return IMG_ERRO_MEMORIA;
    int r = vp8_cabecalho(v, d, n);
    if (r) { libera(v); return r; }
    if (v->larg > IMAGEM_LADO_MAX || v->alt > IMAGEM_LADO_MAX || v->larg * v->alt > IMAGEM_PIXELS_MAX) { libera(v); return IMG_ERRO_GRANDE; }
    v->mbl = (v->larg + 15) >> 4;
    v->mba = (v->alt + 15) >> 4;
    v->py = v->mbl * 16;
    v->puv = v->mbl * 8;
    v->intra_t = aloca((size_t)v->mbl * 4);
    v->nz_t = aloca_zerado((size_t)v->mbl);
    v->nzdc_t = aloca_zerado((size_t)v->mbl);
    v->topo_y = aloca((size_t)v->mbl * 16);
    v->topo_u = aloca((size_t)v->mbl * 8);
    v->topo_v = aloca((size_t)v->mbl * 8);
    v->Y = aloca((size_t)v->py * v->mba * 16);
    v->U = aloca((size_t)v->puv * v->mba * 8);
    v->V = aloca((size_t)v->puv * v->mba * 8);
    v->finfo = aloca_zerado((size_t)v->mbl * v->mba * sizeof(filtro_t));
    uint32_t *px = aloca((size_t)v->larg * v->alt * 4);
    if (!v->intra_t || !v->nz_t || !v->nzdc_t || !v->topo_y || !v->topo_u || !v->topo_v || !v->Y || !v->U || !v->V || !v->finfo || !px) {
        libera(px); vp8_liberar(v); libera(v); return IMG_ERRO_MEMORIA;
    }
    memset(v->intra_t, B_DC, (size_t)v->mbl * 4);
    for (int mby = 0; mby < v->mba; mby++) {
        vbool_t *tb = &v->part[mby & (v->n_part - 1)];
        memset(v->intra_l, B_DC, 4);
        v->nz_l = 0; v->nzdc_l = 0;
        for (int mbx = 0; mbx < v->mbl; mbx++) vp8_macrobloco(v, mbx, mby, tb);
    }
    if (v->tipo_filtro > 0) vp8_filtrar(v);
    /* croma a RGB, por pares de líneas como libwebp */
    int w = v->larg, h = v->alt;
    const uint8_t *Y = v->Y, *U = v->U, *V = v->V;
    int py = v->py, puv = v->puv;
    sobremostrar(Y, NULL, U, V, U, V, px, NULL, w);
    for (int y = 1; y + 1 < h; y += 2)
        sobremostrar(Y + (size_t)y * py, Y + (size_t)(y + 1) * py, U + (size_t)((y - 1) >> 1) * puv, V + (size_t)((y - 1) >> 1) * puv,
                     U + (size_t)((y + 1) >> 1) * puv, V + (size_t)((y + 1) >> 1) * puv, px + (size_t)y * w, px + (size_t)(y + 1) * w, w);
    if (!(h & 1) && h > 1) {
        const uint8_t *u = U + (size_t)(h / 2 - 1) * puv, *vv = V + (size_t)(h / 2 - 1) * puv;
        sobremostrar(Y + (size_t)(h - 1) * py, NULL, u, vv, u, vv, px + (size_t)(h - 1) * w, NULL, w);
    }
    vp8_liberar(v);
    libera(v);
    *saida = px; *pl = w; *pa = h;
    return 0;
}

/* =================================================================== VP8L (sin pérdida) */

/* Lector de bits del VP8L (del menos significativo al más). Pasado el final se leen ceros, que
 * se cuentan aparte («falsos»): si se llegan a consumir, el flujo está truncado. */
typedef struct {
    const uint8_t *p, *fim;
    uint64_t val;
    int nbits, falsos;
    int fora;
} lbits_t;

static void lb_encher(lbits_t *b)
{
    while (b->nbits <= 56) {
        uint64_t c = 0;
        if (b->p < b->fim) c = *b->p++;
        else b->falsos += 8;
        b->val |= c << b->nbits;
        b->nbits += 8;
    }
}

static void lb_pular(lbits_t *b, int n)
{
    b->val >>= n;
    b->nbits -= n;
    if (b->nbits < b->falsos) { b->fora = 1; b->falsos = b->nbits; }
}

static uint32_t lb_ver(lbits_t *b, int n) { if (b->nbits < n) lb_encher(b); return (uint32_t)(b->val & ((1ull << n) - 1)); }

static uint32_t lb_ler(lbits_t *b, int n)
{
    if (!n) return 0;
    uint32_t v = lb_ver(b, n);
    lb_pular(b, n);
    return v;
}

/* Código de Huffman canónico: tabla rápida de 8 bits y, para los códigos más largos, la
 * decodificación canónica bit a bit (la de «puff»). Un código de un solo símbolo no gasta bits. */
#define HF_RAPIDO 8
typedef struct {
    uint16_t rapido[1 << HF_RAPIDO];   /* (comprimento << 12) | símbolo; 0 = no cabe en 8 bits */
    uint16_t conta[16];
    uint16_t *simb;                     /* símbolos por longitud */
    int unico;                          /* >= 0: el único símbolo (0 bits) */
} huff_t;

static uint32_t inverter(uint32_t c, int n)
{
    uint32_t r = 0;
    while (n-- > 0) { r = (r << 1) | (c & 1); c >>= 1; }
    return r;
}

/* comp[]: longitudes; simb: n entradas reservadas por quien llama. 0 = ok. */
static int huff_construir(huff_t *h, const uint8_t *comp, int n, uint16_t *simb)
{
    memset(h->conta, 0, sizeof h->conta);
    memset(h->rapido, 0, sizeof h->rapido);
    h->simb = simb;
    h->unico = -1;
    int nao_zero = 0, ultimo = 0;
    for (int i = 0; i < n; i++) { if (comp[i] > 15) return WEBP_ERRO; h->conta[comp[i]]++; if (comp[i]) { nao_zero++; ultimo = i; } }
    if (nao_zero == 0) return WEBP_ERRO;
    if (nao_zero == 1) { h->unico = ultimo; return 0; }
    h->conta[0] = 0;
    int resta = 1;
    for (int l = 1; l < 16; l++) { resta <<= 1; resta -= h->conta[l]; if (resta < 0) return WEBP_ERRO; }
    if (resta != 0) return WEBP_ERRO;   /* código incompleto */
    uint16_t desl[16];
    desl[1] = 0;
    for (int l = 1; l < 15; l++) desl[l + 1] = (uint16_t)(desl[l] + h->conta[l]);
    for (int i = 0; i < n; i++) if (comp[i]) simb[desl[comp[i]]++] = (uint16_t)i;
    /* tabla rápida: los códigos canónicos de hasta 8 bits, invertidos (se leen bit a bit desde el menos significativo) */
    uint32_t cod = 0;
    int k = 0;
    for (int l = 1; l <= HF_RAPIDO; l++) {
        for (int j = 0; j < h->conta[l]; j++, k++) {
            uint32_t r = inverter(cod, l);
            for (uint32_t e = r; e < (1u << HF_RAPIDO); e += 1u << l) h->rapido[e] = (uint16_t)(l << 12 | simb[k]);
            cod++;
        }
        cod <<= 1;
    }
    return 0;
}

static int huff_ler(huff_t *h, lbits_t *b)
{
    if (h->unico >= 0) return h->unico;
    uint32_t v = lb_ver(b, 16);
    uint16_t e = h->rapido[v & ((1 << HF_RAPIDO) - 1)];
    if (e) { lb_pular(b, e >> 12); return e & 0xfff; }
    int cod = 0, prim = 0, ind = 0;
    for (int l = 1; l < 16; l++) {
        cod |= (int)((v >> (l - 1)) & 1);
        int c = h->conta[l];
        if (cod - c < prim) { lb_pular(b, l); return h->simb[ind + (cod - prim)]; }
        ind += c; prim += c; prim <<= 1; cod <<= 1;
    }
    b->fora = 1;
    return 0;
}

#define NUM_LIT 256
#define NUM_COMP 24
#define NUM_DIST 40

typedef struct { huff_t h[5]; uint16_t *simb; } grupo_t;

typedef struct {
    lbits_t b;
    int larg, alt;
} vp8l_t;

static const uint8_t ordem_cl[19] = { 17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };

static const uint8_t plano_dist[120] = {
    0x18, 0x07, 0x17, 0x19, 0x28, 0x06, 0x27, 0x29, 0x16, 0x1a, 0x26, 0x2a, 0x38, 0x05, 0x37, 0x39, 0x15, 0x1b, 0x36, 0x3a,
    0x25, 0x2b, 0x48, 0x04, 0x47, 0x49, 0x14, 0x1c, 0x35, 0x3b, 0x46, 0x4a, 0x24, 0x2c, 0x58, 0x45, 0x4b, 0x34, 0x3c, 0x03,
    0x57, 0x59, 0x13, 0x1d, 0x56, 0x5a, 0x23, 0x2d, 0x44, 0x4c, 0x55, 0x5b, 0x33, 0x3d, 0x68, 0x02, 0x67, 0x69, 0x12, 0x1e,
    0x66, 0x6a, 0x22, 0x2e, 0x54, 0x5c, 0x43, 0x4d, 0x65, 0x6b, 0x32, 0x3e, 0x78, 0x01, 0x77, 0x79, 0x53, 0x5d, 0x11, 0x1f,
    0x64, 0x6c, 0x42, 0x4e, 0x76, 0x7a, 0x21, 0x2f, 0x75, 0x7b, 0x31, 0x3f, 0x63, 0x6d, 0x52, 0x5e, 0x00, 0x74, 0x7c, 0x41,
    0x4f, 0x10, 0x20, 0x62, 0x6e, 0x30, 0x73, 0x7d, 0x51, 0x5f, 0x40, 0x72, 0x7e, 0x61, 0x6f, 0x50, 0x71, 0x7f, 0x60, 0x70
};

/* Lee un código (simple o normal) de n símbolos. comp: n bytes de trabajo. */
static int ler_codigo(lbits_t *b, int n, uint8_t *comp, huff_t *h, uint16_t *simb)
{
    memset(comp, 0, (size_t)n);
    if (lb_ler(b, 1)) {   /* código simple: 1 o 2 símbolos */
        int ns = (int)lb_ler(b, 1) + 1;
        int s0 = (int)lb_ler(b, lb_ler(b, 1) ? 8 : 1);
        if (s0 >= n) return WEBP_ERRO;
        comp[s0] = 1;
        if (ns == 2) { int s1 = (int)lb_ler(b, 8); if (s1 >= n) return WEBP_ERRO; comp[s1] = 1; }
    } else {
        uint8_t clc[19];
        memset(clc, 0, sizeof clc);
        int nc = (int)lb_ler(b, 4) + 4;
        for (int i = 0; i < nc; i++) clc[ordem_cl[i]] = (uint8_t)lb_ler(b, 3);
        huff_t hc;
        uint16_t sc[19];
        if (huff_construir(&hc, clc, 19, sc)) return WEBP_ERRO;
        int max_s = n;
        if (lb_ler(b, 1)) {
            int nb = 2 + 2 * (int)lb_ler(b, 3);
            max_s = 2 + (int)lb_ler(b, nb);
            if (max_s > n) return WEBP_ERRO;
        }
        int s = 0, ant = 8;
        while (s < n) {
            if (max_s-- == 0) break;
            int c = huff_ler(&hc, b);
            if (b->fora) return WEBP_ERRO;
            if (c < 16) { comp[s++] = (uint8_t)c; if (c) ant = c; }
            else {
                static const uint8_t extra[3] = { 2, 3, 7 }, base[3] = { 3, 3, 11 };
                int rep = (int)lb_ler(b, extra[c - 16]) + base[c - 16];
                if (s + rep > n) return WEBP_ERRO;
                int val = c == 16 ? ant : 0;
                while (rep-- > 0) comp[s++] = (uint8_t)val;
            }
        }
    }
    if (b->fora) return WEBP_ERRO;
    return huff_construir(h, comp, n, simb);
}

static int sub_tam(int t, int bits) { return (t + (1 << bits) - 1) >> bits; }

static int distancia(lbits_t *b, int sim)
{
    if (sim < 4) return sim + 1;
    int eb = (sim - 2) >> 1;
    int off = (2 + (sim & 1)) << eb;
    return off + (int)lb_ler(b, eb) + 1;
}

static int imagem_fluxo(vp8l_t *L, int xs, int ys, int nivel0, uint32_t **saida);

/* Datos de una imagen (o subimagen) con sus códigos de Huffman, caché de colores y LZ77. */
static int decodificar_dados(vp8l_t *L, int xs, int ys, int nivel0, int cc_bits, uint32_t *dados)
{
    lbits_t *b = &L->b;
    uint32_t *meta = NULL;
    int meta_bits = 0, meta_l = 0, ngr = 1;
    int r = WEBP_ERRO;
    if (nivel0 && lb_ler(b, 1)) {
        meta_bits = (int)lb_ler(b, 3) + 2;
        meta_l = sub_tam(xs, meta_bits);
        int mh = sub_tam(ys, meta_bits);
        if (imagem_fluxo(L, meta_l, mh, 0, &meta)) return WEBP_ERRO;
        for (int i = 0; i < meta_l * mh; i++) {
            meta[i] = (meta[i] >> 8) & 0xffff;
            if ((int)meta[i] >= ngr) ngr = (int)meta[i] + 1;
        }
        if (ngr > 4096) { libera(meta); return WEBP_NAO; }
    }
    int cc_tam = cc_bits ? 1 << cc_bits : 0;
    int tam_alf[5] = { NUM_LIT + NUM_COMP + cc_tam, NUM_LIT, NUM_LIT, NUM_LIT, NUM_DIST };
    int por_grupo = tam_alf[0] + 3 * NUM_LIT + NUM_DIST;
    grupo_t *gr = aloca_zerado((size_t)ngr * sizeof(grupo_t));
    uint16_t *simb = aloca((size_t)ngr * (size_t)por_grupo * 2);
    uint8_t *comp = aloca((size_t)tam_alf[0]);
    uint32_t *cache = cc_tam ? aloca_zerado((size_t)cc_tam * 4) : NULL;
    if (!gr || !simb || !comp || (cc_tam && !cache)) { r = IMG_ERRO_MEMORIA; goto fim; }
    for (int g = 0; g < ngr; g++) {
        uint16_t *s = simb + (size_t)g * por_grupo;
        for (int j = 0; j < 5; j++) {
            if (ler_codigo(b, tam_alf[j], comp, &gr[g].h[j], s)) goto fim;
            s += tam_alf[j];
        }
    }
    {
        int total = xs * ys, pos = 0, ult_cache = 0;
        int mascara = meta_bits ? (1 << meta_bits) - 1 : 0;
        int x = 0, y = 0;
        grupo_t *G = &gr[0];
        while (pos < total) {
            if (meta_bits && (x & mascara) == 0) G = &gr[meta[(y >> meta_bits) * meta_l + (x >> meta_bits)]];
            int c = huff_ler(&G->h[0], b);
            if (c < NUM_LIT) {
                int rr = huff_ler(&G->h[1], b);
                int bb = huff_ler(&G->h[2], b);
                int aa = huff_ler(&G->h[3], b);
                dados[pos++] = (uint32_t)aa << 24 | (uint32_t)rr << 16 | (uint32_t)c << 8 | (uint32_t)bb;
                if (++x >= xs) { x = 0; y++; }
            } else if (c < NUM_LIT + NUM_COMP) {
                int comp_c = distancia(b, c - NUM_LIT);
                int ds = huff_ler(&G->h[4], b);
                int dc = distancia(b, ds);
                int dist;
                if (dc > 120) dist = dc - 120;
                else {
                    int pc = plano_dist[dc - 1];
                    dist = (pc >> 4) * xs + (8 - (pc & 0xf));
                    if (dist < 1) dist = 1;
                }
                if (b->fora || dist > pos || comp_c > total - pos) goto fim;
                for (int i = 0; i < comp_c; i++, pos++) dados[pos] = dados[pos - dist];
                x += comp_c;
                while (x >= xs) { x -= xs; y++; }
                if (meta_bits && (x & mascara)) G = &gr[meta[(y >> meta_bits) * meta_l + (x >> meta_bits)]];
            } else {
                int k = c - (NUM_LIT + NUM_COMP);
                if (k >= cc_tam) goto fim;
                while (ult_cache < pos) { uint32_t p = dados[ult_cache++]; cache[(0x1e35a7bdu * p) >> (32 - cc_bits)] = p; }
                dados[pos++] = cache[k];
                if (++x >= xs) { x = 0; y++; }
            }
            if (cache) while (ult_cache < pos) { uint32_t p = dados[ult_cache++]; cache[(0x1e35a7bdu * p) >> (32 - cc_bits)] = p; }
            if (b->fora) goto fim;
        }
    }
    r = 0;
fim:
    libera(meta); libera(gr); libera(simb); libera(comp); libera(cache);
    return r;
}

/* ---- transformadas inversas ---- */
enum { T_PRED = 0, T_COR = 1, T_VERDE = 2, T_PALETA = 3 };
typedef struct { int tipo, bits, xs; uint32_t *dados; } transf_t;

static uint32_t media2(uint32_t a, uint32_t b) { return (((a ^ b) & 0xfefefefeu) >> 1) + (a & b); }
static uint32_t soma_px(uint32_t a, uint32_t b)
{
    uint32_t ag = (a & 0xff00ff00u) + (b & 0xff00ff00u), rb = (a & 0x00ff00ffu) + (b & 0x00ff00ffu);
    return (ag & 0xff00ff00u) | (rb & 0x00ff00ffu);
}
static int c255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static uint32_t somar_sub_cheio(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t r = 0;
    for (int s = 0; s < 32; s += 8) r |= (uint32_t)c255((int)((a >> s) & 255) + (int)((b >> s) & 255) - (int)((c >> s) & 255)) << s;
    return r;
}
static uint32_t somar_sub_meio(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t m = media2(a, b), r = 0;
    for (int s = 0; s < 32; s += 8) {
        int x = (int)((m >> s) & 255), y = (int)((c >> s) & 255);
        r |= (uint32_t)c255(x + (x - y) / 2) << s;
    }
    return r;
}
static uint32_t selecionar(uint32_t a, uint32_t b, uint32_t c)
{
    int s = 0;
    for (int k = 0; k < 32; k += 8) {
        int A = (int)((a >> k) & 255), B = (int)((b >> k) & 255), C = (int)((c >> k) & 255);
        s += abs_i(B - C) - abs_i(A - C);
    }
    return s <= 0 ? a : b;
}

static uint32_t preditor(int modo, const uint32_t *p, int w)
{
    uint32_t L = p[-1], T = p[-w], TR = p[-w + 1], TL = p[-w - 1];
    switch (modo) {
    case 0: return 0xff000000u;
    case 1: return L;
    case 2: return T;
    case 3: return TR;
    case 4: return TL;
    case 5: return media2(media2(L, TR), T);
    case 6: return media2(L, TL);
    case 7: return media2(L, T);
    case 8: return media2(TL, T);
    case 9: return media2(T, TR);
    case 10: return media2(media2(L, TL), media2(T, TR));
    case 11: return selecionar(T, L, TL);
    case 12: return somar_sub_cheio(L, T, TL);
    case 13: return somar_sub_meio(L, T, TL);
    }
    return 0xff000000u;   /* 14 y 15: el formato los trata como el 0 */
}

static void inv_pred(const transf_t *t, uint32_t *d, int w, int h)
{
    d[0] = soma_px(d[0], 0xff000000u);
    for (int x = 1; x < w; x++) d[x] = soma_px(d[x], d[x - 1]);
    int tl = sub_tam(w, t->bits);
    for (int y = 1; y < h; y++) {
        uint32_t *l = d + (size_t)y * w;
        l[0] = soma_px(l[0], l[-w]);
        const uint32_t *modos = t->dados + (size_t)(y >> t->bits) * tl;
        for (int x = 1; x < w; x++) {
            int m = (int)((modos[x >> t->bits] >> 8) & 15);
            l[x] = soma_px(l[x], preditor(m, l + x, w));
        }
    }
}

static int delta_cor(int8_t p, int8_t c) { return ((int)p * c) >> 5; }

static void inv_cor(const transf_t *t, uint32_t *d, int w, int h)
{
    int tl = sub_tam(w, t->bits);
    for (int y = 0; y < h; y++) {
        const uint32_t *m = t->dados + (size_t)(y >> t->bits) * tl;
        uint32_t *l = d + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            uint32_t cc = m[x >> t->bits], argb = l[x];
            int8_t g2r = (int8_t)(cc & 255), g2b = (int8_t)((cc >> 8) & 255), r2b = (int8_t)((cc >> 16) & 255);
            int8_t g = (int8_t)(argb >> 8);
            int r = (int)((argb >> 16) & 255), b = (int)(argb & 255);
            r = (r + delta_cor(g2r, g)) & 255;
            b = (b + delta_cor(g2b, g)) & 255;
            b = (b + delta_cor(r2b, (int8_t)r)) & 255;
            l[x] = (argb & 0xff00ff00u) | (uint32_t)r << 16 | (uint32_t)b;
        }
    }
}

static void inv_verde(uint32_t *d, int n)
{
    for (int i = 0; i < n; i++) {
        uint32_t a = d[i], g = (a >> 8) & 255;
        uint32_t rb = ((a & 0x00ff00ffu) + (g << 16 | g)) & 0x00ff00ffu;
        d[i] = (a & 0xff00ff00u) | rb;
    }
}

/* Paleta: d tiene la anchura empaquetada; devuelve una imagen nueva de w x h. */
static uint32_t *inv_paleta(const transf_t *t, const uint32_t *d, int w, int h)
{
    uint32_t *s = aloca((size_t)w * h * 4);
    if (!s) return NULL;
    int bits = t->bits, xs = sub_tam(w, bits), bpp = 8 >> bits, msk = (1 << bpp) - 1, ppb = 1 << bits;
    for (int y = 0; y < h; y++) {
        const uint32_t *l = d + (size_t)y * xs;
        uint32_t *o = s + (size_t)y * w;
        uint32_t emp = 0;
        for (int x = 0; x < w; x++) {
            if ((x & (ppb - 1)) == 0) emp = (l[x >> bits] >> 8) & 255;
            o[x] = t->dados[emp & (uint32_t)msk];
            emp >>= bpp;
        }
    }
    return s;
}

/* Una imagen (nivel0: la principal, con transformadas y meta-códigos) o una subimagen. */
static int imagem_fluxo(vp8l_t *L, int xs, int ys, int nivel0, uint32_t **saida)
{
    lbits_t *b = &L->b;
    transf_t tr[4];
    int ntr = 0, vistos = 0, r = WEBP_ERRO;
    int w = xs;
    uint32_t *dados = NULL;
    memset(tr, 0, sizeof tr);
    if (nivel0) {
        while (lb_ler(b, 1)) {
            int tipo = (int)lb_ler(b, 2);
            if (vistos & (1 << tipo) || ntr >= 4) goto fim;
            vistos |= 1 << tipo;
            transf_t *t = &tr[ntr++];
            t->tipo = tipo;
            t->xs = w;
            if (tipo == T_PRED || tipo == T_COR) {
                t->bits = (int)lb_ler(b, 3) + 2;
                if (imagem_fluxo(L, sub_tam(w, t->bits), sub_tam(ys, t->bits), 0, &t->dados)) goto fim;
            } else if (tipo == T_PALETA) {
                int nc = (int)lb_ler(b, 8) + 1;
                t->bits = nc > 16 ? 0 : nc > 4 ? 1 : nc > 2 ? 2 : 3;
                uint32_t *pal = NULL;
                if (imagem_fluxo(L, nc, 1, 0, &pal)) goto fim;
                t->dados = aloca_zerado(256 * 4);
                if (!t->dados) { libera(pal); r = IMG_ERRO_MEMORIA; goto fim; }
                t->dados[0] = pal[0];
                for (int i = 1; i < nc; i++) t->dados[i] = soma_px(pal[i], t->dados[i - 1]);
                libera(pal);
                w = sub_tam(w, t->bits);
            }
        }
    }
    int cc_bits = 0;
    if (lb_ler(b, 1)) {
        cc_bits = (int)lb_ler(b, 4);
        if (cc_bits < 1 || cc_bits > 11) goto fim;
    }
    if ((long long)w * ys > IMAGEM_PIXELS_MAX) { r = IMG_ERRO_GRANDE; goto fim; }
    dados = aloca((size_t)w * ys * 4);
    if (!dados) { r = IMG_ERRO_MEMORIA; goto fim; }
    if ((r = decodificar_dados(L, w, ys, nivel0, cc_bits, dados)) != 0) goto fim;
    r = WEBP_ERRO;
    /* las transformadas, al revés de como se leyeron */
    for (int i = ntr - 1; i >= 0; i--) {
        transf_t *t = &tr[i];
        switch (t->tipo) {
        case T_PRED: inv_pred(t, dados, t->xs, ys); break;
        case T_COR: inv_cor(t, dados, t->xs, ys); break;
        case T_VERDE: inv_verde(dados, t->xs * ys); break;
        case T_PALETA: {
            uint32_t *n = inv_paleta(t, dados, t->xs, ys);
            if (!n) { r = IMG_ERRO_MEMORIA; goto fim; }
            libera(dados);
            dados = n;
            break;
        }
        }
    }
    *saida = dados;
    dados = NULL;
    r = 0;
fim:
    for (int i = 0; i < 4; i++) libera(tr[i].dados);
    libera(dados);
    return r;
}

static void lb_iniciar(lbits_t *b, const uint8_t *d, uint32_t n)
{
    b->p = d; b->fim = d + n; b->val = 0; b->nbits = 0; b->falsos = 0; b->fora = 0;
}

/* VP8L con su cabecera de 5 bytes -> ARGB. */
static int vp8l_decodificar(const uint8_t *d, uint32_t n, uint32_t **saida, int *pl, int *pa)
{
    if (n < 5 || d[0] != 0x2f) return WEBP_ERRO;
    vp8l_t L;
    lb_iniciar(&L.b, d + 1, n - 1);
    int w = (int)lb_ler(&L.b, 14) + 1, h = (int)lb_ler(&L.b, 14) + 1;
    lb_ler(&L.b, 1);   /* «tiene alfa»: solo una pista */
    if (lb_ler(&L.b, 3) != 0) return WEBP_NAO;
    if (w > IMAGEM_LADO_MAX || h > IMAGEM_LADO_MAX || w * h > IMAGEM_PIXELS_MAX) return IMG_ERRO_GRANDE;
    L.larg = w; L.alt = h;
    int r = imagem_fluxo(&L, w, h, 1, saida);
    if (r) return r;
    *pl = w; *pa = h;
    return 0;
}

/* =================================================================== alfa (ALPH) */

static int alfa_decodificar(const uint8_t *d, uint32_t n, int w, int h, uint32_t *px)
{
    if (n < 2) return WEBP_ERRO;
    int metodo = d[0] & 3, filtro = (d[0] >> 2) & 3;
    if (metodo > 1 || (d[0] >> 6)) return WEBP_NAO;
    uint8_t *a = aloca((size_t)w * h);
    if (!a) return IMG_ERRO_MEMORIA;
    if (metodo == 0) {
        if (n - 1 < (uint32_t)(w * h)) { libera(a); return WEBP_ERRO; }
        memcpy(a, d + 1, (size_t)w * h);
    } else {
        vp8l_t L;
        lb_iniciar(&L.b, d + 1, n - 1);
        L.larg = w; L.alt = h;
        uint32_t *v = NULL;
        int r = imagem_fluxo(&L, w, h, 1, &v);
        if (r) { libera(a); return r; }
        for (int i = 0; i < w * h; i++) a[i] = (uint8_t)(v[i] >> 8);   /* el alfa va en el verde */
        libera(v);
    }
    /* filtros (in situ: cada línea depende de la de encima ya reconstruida) */
    if (filtro) {
        for (int y = 0; y < h; y++) {
            uint8_t *l = a + (size_t)y * w, *ant = y ? l - w : NULL;
            if (filtro == 1 || !ant) {
                uint8_t pr = ant ? ant[0] : 0;
                for (int x = 0; x < w; x++) { l[x] = (uint8_t)(l[x] + pr); pr = l[x]; }
            } else if (filtro == 2) {
                for (int x = 0; x < w; x++) l[x] = (uint8_t)(l[x] + ant[x]);
            } else {
                int top = ant[0], tl = top, esq = top;
                for (int x = 0; x < w; x++) {
                    top = ant[x];
                    int g = esq + top - tl;
                    g = g < 0 ? 0 : g > 255 ? 255 : g;
                    esq = (uint8_t)(l[x] + g);
                    tl = top;
                    l[x] = (uint8_t)esq;
                }
            }
        }
    }
    for (int i = 0; i < w * h; i++) px[i] = (px[i] & 0x00ffffffu) | (uint32_t)a[i] << 24;
    libera(a);
    return 0;
}

/* =================================================================== contenedor */

/* Un cuadro: ALPH opcional + VP8, o VP8L. d apunta a los subtrozos; n su tamaño. */
static int cuadro_decodificar(const uint8_t *d, uint32_t n, uint32_t **px, int *w, int *h)
{
    const uint8_t *alfa = NULL;
    uint32_t n_alfa = 0;
    uint32_t p = 0;
    while (p + 8 <= n) {
        uint32_t t = le32w(d + p + 4);
        if (t > n - p - 8) t = n - p - 8;
        const uint8_t *c = d + p + 8;
        if (!memcmp(d + p, "ALPH", 4)) { alfa = c; n_alfa = t; }
        else if (!memcmp(d + p, "VP8 ", 4)) {
            int r = vp8_decodificar(c, t, px, w, h);
            if (r) return r;
            if (alfa) {
                r = alfa_decodificar(alfa, n_alfa, *w, *h, *px);
                if (r == IMG_ERRO_MEMORIA) { libera(*px); *px = NULL; return r; }
                /* un alfa dañado no tira la imagen: queda opaca */
                if (r) for (int i = 0; i < *w * *h; i++) (*px)[i] |= 0xff000000u;
            }
            return 0;
        } else if (!memcmp(d + p, "VP8L", 4)) return vp8l_decodificar(c, t, px, w, h);
        p += 8 + t + (t & 1);
    }
    return WEBP_ERRO;
}

/* El WebP entero a ARGB sin premultiplicar. */
static int webp_argb(const uint8_t *d, int n, uint32_t **px, int *pl, int *pa)
{
    *px = NULL;
    if (n < 20 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WEBP", 4)) return IMG_ERRO_FORMATO;
    uint32_t tot = le32w(d + 4) + 8;
    if (tot > (uint32_t)n) tot = (uint32_t)n;   /* truncado: se intenta igual */
    const uint8_t *c = d + 12;
    uint32_t resto = tot - 12;
    if (memcmp(c, "VP8X", 4)) return cuadro_decodificar(c, resto, px, pl, pa);
    /* extendido: lienzo y, si es animado, el primer ANMF */
    if (resto < 18) return WEBP_ERRO;
    uint32_t tx = le32w(c + 4);
    int flags = c[8];
    int cl = (int)le24(c + 12) + 1, ca = (int)le24(c + 15) + 1;
    uint32_t p = 8 + tx + (tx & 1);
    if (!(flags & 0x02)) return cuadro_decodificar(c + p, resto > p ? resto - p : 0, px, pl, pa);
    if (cl > IMAGEM_LADO_MAX || ca > IMAGEM_LADO_MAX || cl * ca > IMAGEM_PIXELS_MAX) return IMG_ERRO_GRANDE;
    while (p + 8 <= resto) {
        uint32_t t = le32w(c + p + 4);
        if (t > resto - p - 8) t = resto - p - 8;
        if (!memcmp(c + p, "ANMF", 4) && t >= 16) {
            const uint8_t *f = c + p + 8;
            int fx = (int)le24(f) * 2, fy = (int)le24(f + 3) * 2;
            uint32_t *q = NULL;
            int qw, qh;
            int r = cuadro_decodificar(f + 16, t - 16, &q, &qw, &qh);
            if (r) return r;
            uint32_t *lienzo = aloca_zerado((size_t)cl * ca * 4);   /* transparente */
            if (!lienzo) { libera(q); return IMG_ERRO_MEMORIA; }
            for (int y = 0; y < qh && fy + y < ca; y++)
                for (int x = 0; x < qw && fx + x < cl; x++) lienzo[(size_t)(fy + y) * cl + fx + x] = q[(size_t)y * qw + x];
            libera(q);
            *px = lienzo; *pl = cl; *pa = ca;
            return 0;
        }
        p += 8 + t + (t & 1);
    }
    return WEBP_ERRO;
}

static int webp_para_imagem(const uint8_t *d, int n, imagem_t *img, bool alfa)
{
    img->larg = img->alt = 0;
    img->px = NULL;
    img->formato[0] = 0;
    uint32_t *px;
    int w, h;
    int r = webp_argb(d, n, &px, &w, &h);
    if (r) return r;
    bool tem_alfa = false;
    for (int i = 0; i < w * h; i++) {
        uint32_t a = px[i] >> 24;
        if (a == 255) continue;
        tem_alfa = true;
        if (alfa) continue;
        uint32_t f = 255 - a, rr = (px[i] >> 16) & 255, g = (px[i] >> 8) & 255, b = px[i] & 255;
        px[i] = ((rr * a + 255 * f + 127) / 255) << 16 | ((g * a + 255 * f + 127) / 255) << 8 | ((b * a + 255 * f + 127) / 255);
    }
    if (!alfa) for (int i = 0; i < w * h; i++) px[i] &= 0x00ffffffu;
    img->px = px; img->larg = w; img->alt = h;
    const uint8_t *c = d + 12;
    copia_texto(img->formato, !memcmp(c, "VP8L", 4) ? "WebP VP8L" : tem_alfa ? "WebP VP8 alfa" : !memcmp(c, "VP8X", 4) ? "WebP VP8X" : "WebP VP8",
                sizeof img->formato);
    return 0;
}

int imagem_ler_webp(const uint8_t *d, int n, imagem_t *img) { return webp_para_imagem(d, n, img, false); }
int imagem_ler_webp_alfa(const uint8_t *d, int n, imagem_t *img) { return webp_para_imagem(d, n, img, true); }
