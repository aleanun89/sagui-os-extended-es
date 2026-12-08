// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_3d_unidad.c - prueba en el PC del 3D de base de Carrizo (D638, h634): la lógica pura de gcn_3d.c contra una GPU
 * de software escrita aparte del codificador:
 *   - un intérprete de PM4 que guarda los registros de contexto, de sombreadores y de configuración de usuario;
 *   - un intérprete de la ISA de GCN 3 (lo que usan los sombreadores fijos: MUBUF con formato, VOP1/2/3, VOPC cmpx,
 *     VINTRP, MIMG sample, SOP1, EXP) que decodifica cada palabra por sus campos;
 *   - un rasterizador (regla de arriba a la izquierda, centros en .5, 1/256 de píxel) con interpolación en perspectiva,
 *     prueba de Z, mezcla, máscaras y recortes, que solo escribe si el estado recibido lo permite (formato y mosaico del
 *     destino, CU habilitadas, máscaras de muestras, modo del CB, registros de más o SGPR/VGPR fuera de lo declarado).
 * Comprueba: los sombreadores palabra a palabra donde hay referencia (el «ps_tex» de libdrm), gcn3d_f_razao, la escena de
 * la autoprueba entera píxel a píxel con la referencia de la CPU (y que la comparación nota lo que falta: sin Z, sin
 * mezcla, sin textura, sin alfa, sin niebla, reflejada), los vértices v2, sustituir/modular, tijera, máscara de color,
 * las ocho funciones de Z y de alfa, los factores de mezcla y los límites de los paquetes.
 *   gcc -DR600_ANFITRION -Ikernel/inc tests/gcn_3d_unidad.c kernel/dispositivos/gcn_3d.c kernel/dispositivos/gcn_isa.c
 *       kernel/dispositivos/gcn_pm4.c kernel/dispositivos/gcn_tri.c kernel/dispositivos/gcn_sdma.c ... -lm */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gcn_3d.h"
#include "gcn_tri.h"

static int falhas;
#define OK(c, ...) do { if (!(c)) { falhas++; printf("FALLO %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static float f_de(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
static uint32_t b_de(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }

/* ---------------------------------------------------------------- la memoria de la GPU */
#define MC0     0xF400A00000ull
#define MEM_B   (4u << 20)
static uint8_t memoria[MEM_B];
static uint32_t gpu_erros;
static char gpu_erro[160];
#define ERRO(...) do { if (!gpu_erros++) snprintf(gpu_erro, sizeof gpu_erro, __VA_ARGS__); } while (0)

static uint8_t *mem(uint64_t mc, uint32_t n)
{
    if (mc < MC0 || mc + n > MC0 + MEM_B) { ERRO("acceso fuera de la memoria: %llx + %u", (unsigned long long)mc, n); return NULL; }
    return memoria + (mc - MC0);
}
static uint32_t mem32(uint64_t mc) { uint8_t *p = mem(mc, 4); uint32_t v = 0; if (p) memcpy(&v, p, 4); return v; }

/* ---------------------------------------------------------------- registros */
static uint32_t ctx[0x400], sh[0x400], uc[0x400];
static uint32_t prim_type;      /* VGT_PRIMITIVE_TYPE, solo si llegó con índice 1 */
static uint32_t n_draws, ps_px;
static uint32_t z_buf[256 * 256];   /* el Z (la GPU lo guarda en mosaico; aquí, por su base) */
static uint64_t z_buf_mc;
#define CTX(r) ctx[(r) - 0xA000u]
#define SH(r)  sh[(r) - 0x2C00u]

/* ---------------------------------------------------------------- el intérprete de la ISA */
typedef struct {
    uint32_t v[64];             /* VGPR (bits) */
    uint32_t s[128];            /* SGPR */
    uint64_t exec;
    uint32_t nv, ns;            /* declarados en RSRC1 */
    /* PS */
    const float (*attr)[3][4];  /* [param][vértice][canal] */
    float bi, bj;
    /* salidas */
    float pos[4], par[8][4], mrt[4];
    bool tem_pos, tem_mrt, morto;
    uint32_t npar;
} onda_t;

static uint32_t *vg(onda_t *o, uint32_t i) { static uint32_t lixo; if (i >= o->nv) { ERRO("VGPR v%u fuera de los %u declarados", i, o->nv); return &lixo; } return &o->v[i]; }
static uint32_t *sg(onda_t *o, uint32_t i) { static uint32_t lixo; if (i >= o->ns && i < 102u) { ERRO("SGPR s%u fuera de los %u declarados", i, o->ns); return &lixo; } return &o->s[i]; }

static uint32_t origem(onda_t *o, uint32_t src, const uint32_t **pc)
{
    if (src >= 256u) return *vg(o, src - 256u);
    if (src == 255u) return *(*pc)++;
    if (src < 102u) return *sg(o, src);
    if (src == 124u || src == 126u || src == 127u || src == 106u || src == 107u) return o->s[src];
    if (src >= 128u && src <= 192u) return src - 128u;
    if (src == 240u) return b_de(0.5f);
    if (src == 242u) return b_de(1.0f);
    if (src == 243u) return b_de(-1.0f);
    if (src == 244u) return b_de(2.0f);
    ERRO("origen %u desconocido", src);
    return 0;
}

static uint32_t meio_de(float f)   /* float -> medio float (redondeo hacia cero, como pkrtz) */
{
    uint32_t b = b_de(f), s = (b >> 16) & 0x8000u;
    int e = (int)((b >> 23) & 0xFF) - 127;
    uint32_t m = b & 0x7FFFFFu;
    if (e < -14) return s;
    if (e > 15) return s | 0x7BFFu;
    return s | (uint32_t)(e + 15) << 10 | m >> 13;
}
static float de_meio(uint32_t h)
{
    uint32_t e = (h >> 10) & 0x1Fu, m = h & 0x3FFu;
    float f = e ? ldexpf((float)(m | 0x400u), (int)e - 25) : ldexpf((float)m, -24);
    return h & 0x8000u ? -f : f;
}

/* Descriptor de búfer: carga con formato. */
static void carregar_fmt(onda_t *o, uint32_t vdata, uint32_t srsrc, uint32_t off, uint32_t idx)
{
    uint32_t d0 = *sg(o, srsrc), d1 = *sg(o, srsrc + 1), nrec = *sg(o, srsrc + 2), d3 = *sg(o, srsrc + 3);
    uint64_t base = d0 | (uint64_t)(d1 & 0xFFFFu) << 32;
    uint32_t passo = (d1 >> 16) & 0x3FFFu, fmt = (d3 >> 15) & 0xFu, num = (d3 >> 12) & 7u, tam = fmt == 10u ? 4u : fmt == 11u ? 8u : fmt == 14u ? 16u : 0u;
    float c[4] = { 0, 0, 0, 1 }, sai[4];
    uint32_t onde = off + idx * passo;
    if (d3 >> 30) ERRO("el descriptor en s%u no es de bufer", srsrc);
    if (!tam) ERRO("formato de bufer %u desconocido", fmt);
    if (onde + tam > nrec) memset(c, 0, sizeof c);   /* fuera del búfer: ceros */
    else {
        const uint8_t *p = mem(base + onde, tam);
        if (!p) return;
        if (fmt == 10u) { if (num != 0u) ERRO("8_8_8_8 sin UNORM"); for (int k = 0; k < 4; k++) c[k] = (float)p[k] / 255.0f; }
        else { if (num != 7u) ERRO("formato de 32 bits sin FLOAT"); for (uint32_t k = 0; k < tam / 4u; k++) memcpy(&c[k], p + 4 * k, 4); }
    }
    for (int k = 0; k < 4; k++) {
        uint32_t sel = (d3 >> (3 * k)) & 7u;
        sai[k] = sel == 0u ? 0.0f : sel == 1u ? 1.0f : sel >= 4u ? c[sel - 4u] : 0.0f;
        if (sel == 2u || sel == 3u) ERRO("DST_SEL %u", sel);
    }
    for (uint32_t k = 0; k < 4; k++) *vg(o, vdata + k) = b_de(sai[k]);
}

/* Descriptor de imagen y de muestreador: una muestra 2D. */
static uint32_t texel(uint64_t base, uint32_t passo, int x, int y) { return mem32(base + ((uint64_t)y * passo + (uint32_t)x) * 4u); }
static int envolver(int c, int n, uint32_t modo)
{
    if (modo == 0u) { c %= n; return c < 0 ? c + n : c; }
    if (modo == 2u) return c < 0 ? 0 : c >= n ? n - 1 : c;
    if (modo == 1u) { int p = 2 * n; c %= p; if (c < 0) c += p; return c < n ? c : p - 1 - c; }
    ERRO("envoltura %u", modo);
    return 0;
}
static void amostrar(onda_t *o, uint32_t vdata, uint32_t vaddr, uint32_t srsrc, uint32_t ssamp)
{
    uint32_t t[8], q[4];
    for (uint32_t k = 0; k < 8; k++) t[k] = *sg(o, srsrc + k);
    for (uint32_t k = 0; k < 4; k++) q[k] = *sg(o, ssamp + k);
    uint64_t base = ((uint64_t)t[0] << 8) | ((uint64_t)(t[1] & 0xFFu) << 40);
    int W = (int)(t[2] & 0x3FFFu) + 1, H = (int)((t[2] >> 14) & 0x3FFFu) + 1;
    uint32_t passo = ((t[4] >> 13) & 0x3FFFu) + 1u;
    if (((t[1] >> 20) & 0x3Fu) != 10u || ((t[1] >> 26) & 0xFu) != 0u) ERRO("textura que no es 8_8_8_8 UNORM");
    if ((t[3] >> 28) != 9u) ERRO("textura que no es 2D (tipo %u)", t[3] >> 28);
    if (((t[3] >> 20) & 0x1Fu) != 8u) ERRO("textura con el indice de mosaico %u (lineal es 8)", (t[3] >> 20) & 0x1Fu);
    if (passo & 63u) ERRO("paso de textura %u sin alinear a 64", passo);
    if (!(q[0] >> 31)) ERRO("muestreador sin COMPAT_MODE");
    float u = f_de(*vg(o, vaddr)) * (float)W, v = f_de(*vg(o, vaddr + 1)) * (float)H, c[4];
    bool lin = ((q[2] >> 20) & 3u) != 0;   /* la escena y las pruebas amplían: el filtro de ampliar */
    if (((q[2] >> 20) & 3u) > 1u || ((q[2] >> 22) & 3u) > 1u || ((q[2] >> 26) & 3u)) ERRO("filtro no esperado (%x)", q[2]);
    if (!lin) {
        uint32_t p = texel(base, passo, envolver((int)floorf(u), W, q[0] & 7u), envolver((int)floorf(v), H, (q[0] >> 3) & 7u));
        for (int k = 0; k < 4; k++) c[k] = (float)((p >> (8 * k)) & 0xFFu) / 255.0f;
    } else {
        float fu = u - 0.5f, fv = v - 0.5f;
        int x0 = (int)floorf(fu), y0 = (int)floorf(fv);
        float ax = fu - (float)x0, ay = fv - (float)y0;
        for (int k = 0; k < 4; k++) c[k] = 0;
        for (int j = 0; j < 2; j++)
            for (int i = 0; i < 2; i++) {
                uint32_t p = texel(base, passo, envolver(x0 + i, W, q[0] & 7u), envolver(y0 + j, H, (q[0] >> 3) & 7u));
                float w = (i ? ax : 1 - ax) * (j ? ay : 1 - ay);
                for (int k = 0; k < 4; k++) c[k] += w * (float)((p >> (8 * k)) & 0xFFu) / 255.0f;
            }
    }
    for (uint32_t k = 0; k < 4; k++) {
        uint32_t sel = (t[3] >> (3 * k)) & 7u;
        *vg(o, vdata + k) = b_de(sel == 0u ? 0.0f : sel == 1u ? 1.0f : c[sel >= 4u ? sel - 4u : 0]);
    }
}

static bool comparar(uint32_t c, float a, float b)
{
    switch (c) {
    case 0: return false; case 1: return a < b; case 2: return a == b; case 3: return a <= b; case 4: return a > b;
    case 5: return a != b; case 6: return a >= b; case 15: return true;
    }
    ERRO("comparacion %u", c);
    return false;
}

/* Ejecuta el sombreador de «mc». ps: true en un PS (hay interpolación y exportación a mrt). */
static void executar(onda_t *o, uint64_t mc, bool ps)
{
    const uint32_t *pc = (const uint32_t *)mem(mc, GCN3D_SOMBRA_BYTES);
    if (!pc) return;
    for (uint32_t passos = 0; passos < 200u; passos++) {
        uint32_t w = *pc++;
        if ((w >> 23) == 0x17Fu) {                                   /* SOPP */
            uint32_t op = (w >> 16) & 0x7Fu;
            if (op == 1u) return;                                    /* s_endpgm */
            if (op != 0u && op != 0x0Cu) ERRO("SOPP %u", op);
        } else if ((w >> 23) == 0x17Du) {                            /* SOP1 */
            uint32_t sdst = (w >> 16) & 0x7Fu, op = (w >> 8) & 0xFFu, ss = w & 0xFFu;
            if (op == 0u) o->s[sdst] = origem(o, ss, &pc);
            else if (op == 1u) {                                     /* s_mov_b64 */
                uint64_t x = ss == 126u ? o->exec : ((uint64_t)*sg(o, ss + 1) << 32 | *sg(o, ss));
                if (sdst == 126u) o->exec = x; else { *sg(o, sdst) = (uint32_t)x; *sg(o, sdst + 1) = (uint32_t)(x >> 32); }
            } else if (op == 7u) { if (sdst != 126u || ss != 126u) ERRO("s_wqm_b64 que no es de exec"); }   /* una sola fila de la onda: nada */
            else ERRO("SOP1 %u", op);
        } else if ((w >> 26) == 0x34u) {                             /* VOP3 */
            uint32_t op = (w >> 16) & 0x3FFu, vd = w & 0xFFu, w1 = *pc++;
            const uint32_t *sem = NULL;
            float a = f_de(origem(o, w1 & 0x1FFu, &sem)), b = f_de(origem(o, (w1 >> 9) & 0x1FFu, &sem));
            if (op == 0x296u) *vg(o, vd) = meio_de(a) | meio_de(b) << 16;
            else ERRO("VOP3 %x", op);
        } else if ((w >> 26) == 0x35u) {                             /* VINTRP */
            uint32_t vd = (w >> 18) & 0xFFu, op = (w >> 16) & 3u, at = (w >> 10) & 0x3Fu, ch = (w >> 8) & 3u, vs = w & 0xFFu;
            if (!ps || !o->attr) { ERRO("interpolacion fuera de un PS"); continue; }
            if (o->s[124] != 0x9A5C0000u) ERRO("M0 no lleva la mascara de primitivas (%x)", o->s[124]);
            if (at >= (CTX(0xA1B6u) & 0x3Fu)) ERRO("atributo %u fuera de SPI_PS_IN_CONTROL", at);
            uint32_t par = CTX(0xA191u + at) & 0x3Fu;
            if (par >= o->npar) ERRO("SPI_PS_INPUT_CNTL_%u apunta al parametro %u, que el VS no exporta", at, par);
            const float (*A)[4] = o->attr[par < 8u ? par : 0];
            float x = f_de(*vg(o, vs));
            if (op == 0u) *vg(o, vd) = b_de((A[1][ch] - A[0][ch]) * x + A[0][ch]);
            else if (op == 1u) *vg(o, vd) = b_de((A[2][ch] - A[0][ch]) * x + f_de(*vg(o, vd)));
            else ERRO("VINTRP %u", op);
        } else if ((w >> 26) == 0x31u) {                             /* EXP */
            uint32_t en = w & 0xFu, alvo = (w >> 4) & 0x3Fu, w1 = *pc++;
            bool compr = (w >> 10) & 1u;
            float x[4] = { 0, 0, 0, 0 };
            if (compr) {
                uint32_t a = *vg(o, w1 & 0xFFu), b = *vg(o, (w1 >> 8) & 0xFFu);   /* comprimida: solo los dos primeros orígenes */
                x[0] = de_meio(a & 0xFFFFu); x[1] = de_meio(a >> 16); x[2] = de_meio(b & 0xFFFFu); x[3] = de_meio(b >> 16);
            } else
                for (uint32_t k = 0; k < 4; k++) if (en & (1u << k)) x[k] = f_de(*vg(o, (w1 >> (8 * k)) & 0xFFu));
            if (alvo == 12u) { memcpy(o->pos, x, sizeof x); o->tem_pos = true; }
            else if (alvo >= 32u && alvo < 40u) { memcpy(o->par[alvo - 32u], x, sizeof x); if (alvo - 31u > o->npar) o->npar = alvo - 31u; }
            else if (alvo == 0u) {
                if (!compr || !((w >> 12) & 1u) || !((w >> 11) & 1u)) ERRO("mrt0 sin compr, vm o done");
                memcpy(o->mrt, x, sizeof x); o->tem_mrt = true; o->morto = !(o->exec & 1u);
            } else ERRO("exportacion a %u", alvo);
        } else if ((w >> 26) == 0x38u) {                             /* MUBUF */
            uint32_t op = (w >> 18) & 0x7Fu, w1 = *pc++;
            if (op != 3u || !((w >> 13) & 1u) || ((w >> 12) & 1u) || (w1 >> 24) != 128u) { ERRO("MUBUF %x %x", w, w1); continue; }
            carregar_fmt(o, (w1 >> 8) & 0xFFu, ((w1 >> 16) & 0x1Fu) << 2, w & 0xFFFu, *vg(o, w1 & 0xFFu));
        } else if ((w >> 26) == 0x3Cu) {                             /* MIMG */
            uint32_t op = (w >> 18) & 0x7Fu, w1 = *pc++;
            if (op != 0x20u || ((w >> 8) & 0xFu) != 0xFu) { ERRO("MIMG %x", w); continue; }
            amostrar(o, (w1 >> 8) & 0xFFu, w1 & 0xFFu, ((w1 >> 16) & 0x1Fu) << 2, ((w1 >> 21) & 0x1Fu) << 2);
        } else if ((w >> 25) == 0x3Fu) {                             /* VOP1 */
            uint32_t vd = (w >> 17) & 0xFFu, op = (w >> 9) & 0xFFu, x = origem(o, w & 0x1FFu, &pc);
            if (op == 1u) *vg(o, vd) = x;
            else if (op == 0x22u) *vg(o, vd) = b_de(1.0f / f_de(x));
            else ERRO("VOP1 %x", op);
        } else if ((w >> 25) == 0x3Eu) {                             /* VOPC */
            uint32_t op = (w >> 17) & 0xFFu, v1 = (w >> 9) & 0xFFu, x = origem(o, w & 0x1FFu, &pc);
            if (op < 0x50u || op > 0x5Fu) { ERRO("VOPC %x", op); continue; }
            if (!(CTX(0xA203u) & 0x40u)) ERRO("descarte sin KILL_ENABLE en DB_SHADER_CONTROL");
            if (!comparar(op - 0x50u, f_de(x), f_de(*vg(o, v1)))) o->exec &= ~1ull;
        } else if (!(w >> 31)) {                                     /* VOP2 */
            uint32_t op = (w >> 25) & 0x3Fu, vd = (w >> 17) & 0xFFu, v1 = (w >> 9) & 0xFFu;
            float a = f_de(origem(o, w & 0x1FFu, &pc)), b = f_de(*vg(o, v1));
            if (op == 1u) *vg(o, vd) = b_de(a + b);
            else if (op == 2u) *vg(o, vd) = b_de(a - b);
            else if (op == 5u) *vg(o, vd) = b_de(a * b);
            else if (op == 0x0Au) *vg(o, vd) = b_de(a < b ? a : b);
            else if (op == 0x0Bu) *vg(o, vd) = b_de(a > b ? a : b);
            else ERRO("VOP2 %x", op);
        } else ERRO("instruccion %x desconocida", w);
    }
    ERRO("sombreador sin s_endpgm");
}

/* ---------------------------------------------------------------- el rasterizador */
static float sat(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

static float fator(uint32_t f, const float *o, const float *d, int k)
{
    switch (f) {
    case 0: return 0; case 1: return 1; case 2: return o[k]; case 3: return 1 - o[k]; case 4: return o[3]; case 5: return 1 - o[3];
    case 6: return d[3]; case 7: return 1 - d[3]; case 8: return d[k]; case 9: return 1 - d[k];
    case 10: return k == 3 ? 1 : (o[3] < 1 - d[3] ? o[3] : 1 - d[3]);
    }
    ERRO("factor de mezcla %u", f);
    return 0;
}

static void desenhar_tri(const onda_t vsai[3])
{
    double X[3], Y[3], Z[3], W[3];
    float att[8][3][4];
    for (int k = 0; k < 3; k++) {
        W[k] = vsai[k].pos[3];
        double xn = vsai[k].pos[0] / W[k], yn = vsai[k].pos[1] / W[k];
        Z[k] = vsai[k].pos[2] / W[k] * f_de(CTX(0xA113u)) + f_de(CTX(0xA114u));
        X[k] = floor((xn * f_de(CTX(0xA10Fu)) + f_de(CTX(0xA110u))) * 256.0 + 0.5) / 256.0;
        Y[k] = floor((yn * f_de(CTX(0xA111u)) + f_de(CTX(0xA112u))) * 256.0 + 0.5) / 256.0;
        for (int p = 0; p < 8; p++) memcpy(att[p][k], vsai[k].par[p], sizeof att[p][k]);
    }
    double area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
    if (area == 0) return;
    /* El destino y los cuatro recortes. */
    uint32_t info = CTX(0xA31Cu), passo = (CTX(0xA319u) & 0x7FFu) * 8u + 8u;
    uint64_t cb = (uint64_t)CTX(0xA318u) << 8;
    if (((info >> 2) & 0x1Fu) != 10u || ((info >> 8) & 7u) != 0u) { ERRO("CB_COLOR0_INFO %x: no es 8_8_8_8 UNORM", info); return; }
    if ((CTX(0xA31Du) & 0x1Fu) != 8u) { ERRO("destino con el indice de mosaico %u", CTX(0xA31Du) & 0x1Fu); return; }
    bool bgra = ((info >> 11) & 3u) == 1u;
    int x0 = 0, y0 = 0, x1 = 16384, y1 = 16384;
    static const uint16_t rec[4][2] = { { 0xA00C, 0xA00D }, { 0xA081, 0xA082 }, { 0xA090, 0xA091 }, { 0xA094, 0xA095 } };
    for (int r = 0; r < 4; r++) {
        int tx = (int)(CTX(rec[r][0]) & 0x7FFFu), ty = (int)((CTX(rec[r][0]) >> 16) & 0x7FFFu);
        int bx = (int)(CTX(rec[r][1]) & 0x7FFFu), by = (int)((CTX(rec[r][1]) >> 16) & 0x7FFFu);
        if (tx > x0) x0 = tx;
        if (ty > y0) y0 = ty;
        if (bx < x1) x1 = bx;
        if (by < y1) y1 = by;
    }
    uint32_t dc = CTX(0xA200u), zi = CTX(0xA010u), mez = CTX(0xA1E0u), masc = CTX(0xA08Eu) & CTX(0xA08Fu) & 0xFu;
    bool zt = (dc & 2u) && (zi & 3u);
    uint32_t zmax = (zi & 3u) == 1u ? 0xFFFFu : 0xFFFFFFu;
    if (zt) {
        uint64_t zb = (uint64_t)CTX(0xA012u) << 8;
        if (CTX(0xA014u) != CTX(0xA012u) || ((CTX(0xA00Fu) >> 4) & 0xFu) != 2u || !(CTX(0xA00Fu) & 0xFu)) ERRO("DB mal puesto (DEPTH_INFO %x)", CTX(0xA00Fu));
        if ((CTX(0xA016u) & 0x7FFu) * 8u + 8u != passo) ERRO("el paso del Z no es el del color");
        if (zb != z_buf_mc) { z_buf_mc = zb; for (uint32_t i = 0; i < 256u * 256u; i++) z_buf[i] = 0x5A5A5Au; }
        (void)mem(zb, 4);
    }
    onda_t po;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            double px = x + 0.5, py = y + 0.5, b[3];
            bool dentro = true;
            for (int k = 0; k < 3 && dentro; k++) {
                int a = (k + 1) % 3, c = (k + 2) % 3;
                double dx = X[c] - X[a], dy = Y[c] - Y[a];
                double sg = area > 0 ? 1 : -1, e = (dx * (py - Y[a]) - dy * (px - X[a])) * sg, dex = -dy * sg, dey = dx * sg;
                /* dentro si e > 0; justo en la arista, si moverse un poco a la derecha (o, en una horizontal, abajo) entra. */
                if (e < 0 || (e == 0 && !(dex > 0 || (dex == 0 && dey > 0)))) dentro = false;
                b[k] = e / fabs(area);
            }
            if (!dentro) continue;
            if (x >= (int)passo || y >= 256) { ERRO("pixel %d,%d fuera del destino", x, y); continue; }
            double z = b[0] * Z[0] + b[1] * Z[1] + b[2] * Z[2];
            z = z < f_de(CTX(0xA0B4u)) ? f_de(CTX(0xA0B4u)) : z > f_de(CTX(0xA0B5u)) ? f_de(CTX(0xA0B5u)) : z;
            uint32_t zq = (uint32_t)(z * zmax + 0.5), *zp = &z_buf[y * 256 + x];
            if (zt) {
                uint32_t f = (dc >> 4) & 7u, old = *zp;
                bool passa = f == 0 ? false : f == 1 ? zq < old : f == 2 ? zq == old : f == 3 ? zq <= old : f == 4 ? zq > old : f == 5 ? zq != old : f == 6 ? zq >= old : true;
                if (!passa) continue;
            }
            /* Baricéntricas con perspectiva y el PS. */
            double q[3] = { b[0] / W[0], b[1] / W[1], b[2] / W[2] }, qs = q[0] + q[1] + q[2];
            memset(&po, 0, sizeof po);
            po.nv = ((SH(0x2C0Au) & 0x3Fu) + 1u) * 4u; po.ns = (((SH(0x2C0Au) >> 6) & 0xFu) + 1u) * 8u;
            uint32_t nus = (SH(0x2C0Bu) >> 1) & 0x1Fu;
            for (uint32_t i = 0; i < 102u; i++) po.s[i] = i < nus ? SH(0x2C0Cu + i) : 0xBAD00000u + i;
            po.s[nus] = 0x9A5C0000u;       /* la máscara de primitivas */
            po.exec = 1; po.attr = (const float (*)[3][4])att; po.npar = vsai[0].npar;
            po.v[0] = b_de((float)(q[1] / qs)); po.v[1] = b_de((float)(q[2] / qs));
            for (uint32_t i = 2; i < 64u; i++) po.v[i] = 0x7FC00000u;
            executar(&po, (uint64_t)SH(0x2C08u) << 8 | (uint64_t)SH(0x2C09u) << 40, true);
            ps_px++;
            if (!po.tem_mrt) { ERRO("el PS no exporta el color"); continue; }
            if (po.morto) continue;
            if (zt && (dc & 4u)) *zp = zq;
            uint8_t *p = mem(cb + ((uint64_t)y * passo + (uint32_t)x) * 4u, 4);
            if (!p) continue;
            float o[4], d[4], r[4];
            for (int k = 0; k < 4; k++) { o[k] = sat(po.mrt[k]); d[k] = (float)p[bgra && k < 3 ? 2 - k : k] / 255.0f; r[k] = o[k]; }
            if (mez & (1u << 30)) {
                for (int k = 0; k < 4; k++) {
                    uint32_t fo = k < 3 ? mez & 0x1Fu : (mez >> 16) & 0x1Fu, fd = k < 3 ? (mez >> 8) & 0x1Fu : (mez >> 24) & 0x1Fu;
                    uint32_t eq = k < 3 ? (mez >> 5) & 7u : (mez >> 21) & 7u;
                    float so = o[k] * fator(fo, o, d, k), sd = d[k] * fator(fd, o, d, k);
                    if (eq != 0u && eq != 1u && eq != 4u) ERRO("ecuacion %u", eq);
                    r[k] = sat(eq == 0u ? so + sd : eq == 1u ? so - sd : sd - so);
                }
            }
            for (int k = 0; k < 4; k++)
                if (masc & (1u << k)) p[bgra && k < 3 ? 2 - k : k] = (uint8_t)(r[k] * 255.0f + 0.5f);
        }
}

static void gpu_desenhar(uint32_t nvert)
{
    static onda_t vs[3];
    n_draws++;
    if (prim_type != 4u) { ERRO("VGT_PRIMITIVE_TYPE %u (o sin el indice 1)", prim_type); return; }
    if (!(SH(0x2C07u) & 0xFFFFu) || !(SH(0x2C46u) & 0xFFFFu)) { ERRO("RSRC3 sin CU"); return; }
    if ((CTX(0xA202u) & 0x70u) != 0x10u || (CTX(0xA202u) >> 16) != 0xCCu) { ERRO("CB_COLOR_CONTROL %x", CTX(0xA202u)); return; }
    if (CTX(0xA30Eu) != 0xFFFFFFFFu || CTX(0xA1C5u) != 4u || CTX(0xA1C3u) != 4u || CTX(0xA08Du) != 0u || CTX(0xA206u) != 0x43Fu || CTX(0xA1B3u) != 2u) {
        ERRO("estado fijo incompleto"); return;
    }
    if (((CTX(0xA1B1u) >> 1) & 0x1Fu) + 1u < (CTX(0xA1B6u) & 0x3Fu)) ERRO("el PS interpola mas de lo que exporta el VS");
    for (uint32_t t = 0; t + 2u < nvert; t += 3u) {
        for (uint32_t k = 0; k < 3u; k++) {
            onda_t *o = &vs[k];
            memset(o, 0, sizeof *o);
            o->nv = ((SH(0x2C4Au) & 0x3Fu) + 1u) * 4u; o->ns = (((SH(0x2C4Au) >> 6) & 0xFu) + 1u) * 8u;
            uint32_t nus = (SH(0x2C4Bu) >> 1) & 0x1Fu;
            if ((SH(0x2C4Au) >> 24) & 3u) ERRO("VGPR_COMP_CNT distinto de 0");
            for (uint32_t i = 0; i < 102u; i++) o->s[i] = i < nus ? SH(0x2C4Cu + i) : 0xBAD00000u + i;
            for (uint32_t i = 1; i < 64u; i++) o->v[i] = 0x7FC00000u;
            o->v[0] = t + k; o->exec = 1;
            executar(o, (uint64_t)SH(0x2C48u) << 8 | (uint64_t)SH(0x2C49u) << 40, false);
            if (!o->tem_pos) { ERRO("el VS no exporta la posicion"); return; }
            if (o->npar != ((CTX(0xA1B1u) >> 1) & 0x1Fu) + 1u) ERRO("el VS exporta %u parametros y SPI_VS_OUT_CONFIG dice otra cosa", o->npar);
        }
        desenhar_tri(vs);
    }
}

/* ---------------------------------------------------------------- el CP: paquetes */
static void cp(const uint32_t *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; ) {
        uint32_t h = p[i];
        if (h == GCN_PM4_NOP_1) { i++; continue; }
        if ((h >> 30) != 3u) { ERRO("cabecera %x que no es de tipo 3", h); return; }
        uint32_t op = (h >> 8) & 0xFFu, c = ((h >> 16) & 0x3FFFu) + 1u;
        const uint32_t *b = &p[i + 1];
        if (i + 1u + c > n) { ERRO("paquete cortado"); return; }
        if (op == GCN_PM4_SET_CONTEXT_REG || op == GCN_PM4_SET_SH_REG || op == GCN_PM4_SET_UCONFIG_REG) {
            uint32_t off = b[0] & 0xFFFFu, idx = b[0] >> 28;
            uint32_t *t = op == GCN_PM4_SET_CONTEXT_REG ? ctx : op == GCN_PM4_SET_SH_REG ? sh : uc;
            if (off + c - 1u > 0x400u) { ERRO("registro fuera de rango"); return; }
            for (uint32_t k = 0; k + 1u < c; k++) {
                t[off + k] = b[1 + k];
                if (op == GCN_PM4_SET_UCONFIG_REG && off + k == 0x242u) prim_type = idx == 1u ? b[1 + k] : 0xFFu;
                if (op == GCN_PM4_SET_CONTEXT_REG && off + k == 0x2AAu && idx != 1u && b[1 + k]) ERRO("IA_MULTI_VGT_PARAM sin el indice 1");
            }
        } else if (op == GCN_PM4_DRAW_INDEX_AUTO) gpu_desenhar(b[0]);
        else if (op != GCN_PM4_CONTEXT_CONTROL && op != GCN_PM4_INDEX_TYPE && op != GCN_PM4_NUM_INSTANCES && op != GCN_PM4_EVENT_WRITE &&
                 op != GCN_PM4_EVENT_WRITE_EOP && op != GCN_PM4_NOP && op != GCN_PM4_SURFACE_SYNC) ERRO("paquete %x no esperado", op);
        i += 1u + c;
    }
}

/* ---------------------------------------------------------------- el «driver» de la prueba */
#define OFF_SH    0u
#define OFF_VB    (64u * 1024u)
#define OFF_TEX   (512u * 1024u)
#define OFF_COR   (1024u * 1024u)
#define OFF_Z     (2048u * 1024u)
static uint32_t lote[8192];
static gcn_pm4_t lt;
static gcn3d_alvo_t alvo;
static uint32_t n_sh, vb_n;

static uint64_t por_sombra(const uint32_t *w, uint32_t n)
{
    uint64_t mc = MC0 + OFF_SH + n_sh++ * GCN3D_SOMBRA_BYTES;
    memset(mem(mc, GCN3D_SOMBRA_BYTES), 0, GCN3D_SOMBRA_BYTES);
    memcpy(mem(mc, n * 4u), w, n * 4u);
    return mc;
}

static void iniciar(uint32_t larg, uint32_t alt, uint32_t zbits)
{
    memset(ctx, 0xA5, sizeof ctx); memset(sh, 0xA5, sizeof sh); memset(uc, 0, sizeof uc);
    memset(memoria, 0, sizeof memoria);
    gpu_erros = 0; gpu_erro[0] = 0; n_sh = vb_n = n_draws = ps_px = 0; prim_type = 0; z_buf_mc = 0;
    gcn_pm4_iniciar(&lt, lote, 8192);
    OK(gcn_tri_zerar(&lt) && gcn3d_base(&lt), "el contexto a cero y el estado fijo caben");
    OK(lt.n <= GCN_TRI_ZEROS_DW + GCN3D_BASE_DW, "el estado fijo ocupa %u palabras (tope %u)", lt.n - GCN_TRI_ZEROS_DW, GCN3D_BASE_DW);
    alvo = (gcn3d_alvo_t){ MC0 + OFF_COR, (larg + 63u) & ~63u, larg, alt, (alt + 7u) & ~7u, zbits ? MC0 + OFF_Z : 0, zbits, false };
    uint32_t n0 = lt.n;
    OK(gcn3d_alvo(&lt, &alvo), "el destino");
    OK(lt.n - n0 <= GCN3D_ALVO_DW, "el destino ocupa %u palabras (tope %u)", lt.n - n0, GCN3D_ALVO_DW);
}

static uint64_t vs_mc[2], ps_mc_cache[128 * 8];
static uint64_t ps_de(uint32_t bits, uint32_t func)
{
    uint32_t w[GCN3D_SOMBRA_DW], n = gcn3d_ps(w, GCN3D_SOMBRA_DW, bits, func);
    OK(n, "el PS %x/%u se monta", bits, func);
    return por_sombra(w, n);
}
static uint64_t ps_comb_de(const gcn3d_estado_t *e)
{
    uint32_t w[GCN3D_SOMBRA_DW], n = gcn3d_ps_comb(w, GCN3D_SOMBRA_DW, e->ps, e->ps & GCN3D_PS_ALFA ? e->func_alfa : 0u, &e->comb);
    OK(n, "el PS con combinacion se monta");
    return por_sombra(w, n);
}

static void desenhar(const gcn3d_estado_t *e, int tex_l, int tex_a, uint32_t samp, const void *v, uint32_t nvert, uint32_t tipo)
{
    uint32_t w[GCN3D_SOMBRA_DW];
    if (!n_sh) { for (uint32_t i = 0; i < 2; i++) { uint32_t n = gcn3d_vs(w, GCN3D_SOMBRA_DW, i); OK(n, "el VS %u se monta", i); vs_mc[i] = por_sombra(w, n); } memset(ps_mc_cache, 0, sizeof ps_mc_cache); }
    uint32_t ch = e->ps | (e->ps & GCN3D_PS_ALFA ? e->func_alfa : 0u) << 7;
    if (e->ps & GCN3D_PS_COMB) ps_mc_cache[ch] = ps_comb_de(e);
    else if (!ps_mc_cache[ch]) ps_mc_cache[ch] = ps_de(e->ps, e->ps & GCN3D_PS_ALFA ? e->func_alfa : 0u);
    gcn3d_progs_t pr = { vs_mc[tipo], ps_mc_cache[ch] };
    uint32_t n0 = lt.n;
    OK(gcn3d_estado(&lt, &alvo, e, &pr, tipo), "el estado");
    OK(lt.n - n0 <= GCN3D_ESTADO_DW, "el estado ocupa %u palabras (tope %u)", lt.n - n0, GCN3D_ESTADO_DW);
    if (tex_l) {
        uint32_t td[8], sd[4];
        gcn3d_tdesc(td, MC0 + OFF_TEX, (uint32_t)tex_l, (uint32_t)tex_a, ((uint32_t)tex_l + 63u) & ~63u);
        gcn3d_sdesc(sd, samp & 3u, (samp >> 2) & 3u, (samp & 16u) != 0, (samp & 32u) != 0);
        n0 = lt.n;
        OK(gcn3d_textura(&lt, td, sd) && lt.n - n0 <= GCN3D_TEXTURA_DW, "la textura");
    }
    uint32_t bytes = nvert * gcn3d_vert_bytes(tipo);
    memcpy(mem(MC0 + OFF_VB + vb_n, bytes), v, bytes);
    n0 = lt.n;
    OK(gcn3d_desenho(&lt, MC0 + OFF_VB + vb_n, nvert, tipo) && lt.n - n0 <= GCN3D_DESENHO_DW, "el dibujo (%u palabras, tope %u)", lt.n - n0, GCN3D_DESENHO_DW);
    vb_n += (bytes + 63u) & ~63u;
}

static void por_textura(const uint32_t *t, uint32_t l, uint32_t a)
{
    uint32_t passo = (l + 63u) & ~63u;
    for (uint32_t y = 0; y < a; y++) memcpy(mem(MC0 + OFF_TEX + y * passo * 4u, l * 4u), t + y * l, l * 4u);
}

static void limpar(uint32_t cor, bool z)
{
    gcn3d_estado_t e;
    memset(&e, 0, sizeof e);
    e.z_teste = e.z_escrita = z; e.z_func = 7; e.mascara_cor = 0xF;
    uint32_t q[48], x1 = gcn3d_f_razao(alvo.larg, 1), y1 = gcn3d_f_razao(alvo.alt, 1), um = 0x3F800000u;
    const uint32_t xy[6][2] = { { 0, 0 }, { x1, 0 }, { 0, y1 }, { 0, y1 }, { x1, 0 }, { x1, y1 } };
    for (int i = 0; i < 6; i++) { uint32_t *p = q + i * 8; p[0] = xy[i][0]; p[1] = xy[i][1]; p[2] = um; p[3] = um; p[4] = cor; p[5] = p[6] = p[7] = 0; }
    desenhar(&e, 0, 0, 0, q, 6, GCN3D_VS_V1);
}

static void correr(uint32_t *px)
{
    OK(!lt.erro, "el lote no se desborda");
    cp(lote, lt.n);
    for (uint32_t y = 0; y < alvo.alt; y++)
        for (uint32_t x = 0; x < alvo.larg; x++) px[y * alvo.larg + x] = mem32(alvo.cor_mc + (y * alvo.passo_px + x) * 4u) & 0x00FFFFFFu;
    gcn_pm4_iniciar(&lt, lote, 8192);
}

/* La escena, como la dibuja gpu3d_gcn.c. quitar: 0 nada; 1 sin Z; 2 sin mezcla; 3 sin textura; 4 sin la prueba de alfa;
 * 5 sin niebla; 6 la textura reflejada en vertical. */
static void cena(int quitar, gcn3d_cena_res_t *r, uint32_t *px)
{
    static uint32_t vv[GCN3D_CENA_VERTS * 8u];
    uint32_t tx[64], ty[64];
    gcn3d_cena_des_t ds[GCN3D_CENA_DESENHOS];
    gcn3d_cena_textura(tx);
    for (int i = 0; i < 64; i++) ty[i] = quitar == 6 ? tx[(7 - i / 8) * 8 + i % 8] : tx[i];
    gcn3d_cena_vertices(vv, ds);
    iniciar(GCN3D_CENA_LADO, GCN3D_CENA_LADO, 24);
    por_textura(ty, 8, 8);
    limpar(0xFF000000u | GCN3D_CENA_FUNDO, true);
    for (uint32_t i = 0; i < GCN3D_CENA_DESENHOS; i++) {
        gcn3d_estado_t e;
        memset(&e, 0, sizeof e);
        e.z_teste = e.z_escrita = ds[i].z && quitar != 1; e.z_func = 1;
        e.mezcla = ds[i].mezcla && quitar != 2; e.orig_rgb = e.orig_a = 2; e.dest_rgb = e.dest_a = 3;
        e.mascara_cor = 0xF;
        bool tex = ds[i].tex && quitar != 3;
        e.ps = (tex ? GCN3D_PS_TEX : 0u) | (ds[i].alfa && quitar != 4 ? GCN3D_PS_ALFA : 0u) | (ds[i].neblina && quitar != 5 ? GCN3D_PS_NEBLINA : 0u);
        e.func_alfa = 4; e.ref_alfa_f = GCN3D_CENA_REF_ALFA;
        e.neblina_f[2] = 0x3F800000u;
        desenhar(&e, tex ? 8 : 0, 8, 1u | 1u << 2, vv + ds[i].primeiro * 8u, ds[i].n, GCN3D_VS_V1);
    }
    correr(px);
    gcn3d_cena_comparar(px, r);
}

/* Un cuadrado v2 (22 palabras por vértice) de x0,y0 a x1,y1 con coordenadas de textura de 0 a 1. */
static void quad2(uint32_t *v, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t zf, uint32_t rhw, uint32_t cor, uint32_t esp)
{
    const uint32_t c[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 0, 1 }, { 1, 0 }, { 1, 1 } };
    memset(v, 0, 6 * 88);
    for (int i = 0; i < 6; i++) {
        uint32_t *p = v + i * 22;
        p[0] = gcn3d_f_razao(c[i][0] ? x1 : x0, 1); p[1] = gcn3d_f_razao(c[i][1] ? y1 : y0, 1); p[2] = zf; p[3] = rhw; p[4] = cor; p[5] = esp;
        p[6] = c[i][0] ? 0x3F800000u : 0; p[7] = c[i][1] ? 0x3F800000u : 0; p[8] = 0; p[9] = 0x3F800000u;
    }
}

static bool perto(uint32_t a, uint32_t b, int tol)
{
    for (int s = 0; s < 24; s += 8) { int d = (int)((a >> s) & 0xFF) - (int)((b >> s) & 0xFF); if (d < -tol || d > tol) return false; }
    return true;
}

int main(void)
{
    static uint32_t px[256 * 256];
    uint32_t w[GCN3D_SOMBRA_DW], n;

    /* 1. Los float sin float. */
    static const uint32_t pares[][2] = { { 1, 1 }, { 2, 64 }, { 2, 640 }, { 2, 1366 }, { 683, 1 }, { 128, 255 }, { 1, 3 }, { 2047, 2048 }, { 0xFFFFFF, 0xFFFFFF }, { 1, 0xFFFFFF }, { 65535, 7 } };
    for (unsigned i = 0; i < sizeof pares / sizeof pares[0]; i++) {
        float esp = (float)((double)pares[i][0] / (double)pares[i][1]);
        uint32_t g = gcn3d_f_razao(pares[i][0], pares[i][1]);
        OK(g == b_de(esp) || g + 1u == b_de(esp) || g == b_de(esp) + 1u, "f_razao(%u, %u) = %x, esperado %x", pares[i][0], pares[i][1], g, b_de(esp));
    }
    OK(gcn3d_f_razao(0, 5) == 0 && gcn3d_f_razao(64, 1) == 0x42800000u && gcn3d_f_razao(1, 2) == 0x3F000000u, "f_razao exacto en lo exacto");

    /* 2. Los sombreadores, palabra a palabra donde hay referencia. El PS con textura empieza como el «ps_tex» de libdrm
     * (probado en hardware) con otros registros: s12 -> s16, s[14:15] -> s[18:19], v6/v7 -> v2/v3, v[2:5] -> v[4:7]. */
    n = gcn3d_ps(w, GCN3D_SOMBRA_DW, GCN3D_PS_TEX, 0);
    static const uint32_t ps_tex_ini[] = { 0xBEFC0010u, 0xBE92017Eu, 0xBEFE077Eu, 0xD4080400u, 0xD4090401u, 0xD40C0500u, 0xD40D0501u, 0xF0800F00u,
                                           0x00400402u, 0xBEFE0112u, 0xBF8C0F70u };
    OK(n > 11u && !memcmp(w, ps_tex_ini, sizeof ps_tex_ini), "el PS con textura empieza como el ps_tex de libdrm");
    OK(n >= 4u && w[n - 1u] == 0xBF810000u && w[n - 3u] == 0xC4001C0Fu && w[n - 2u] == 0x00000100u, "y termina con exp mrt0 compr done vm y s_endpgm");
    n = gcn3d_ps(w, GCN3D_SOMBRA_DW, GCN3D_PS_TODOS & ~GCN3D_PS_COMB, 4);
    OK(n && n <= GCN3D_SOMBRA_DW, "el PS mas largo cabe (%u palabras de %u)", n, GCN3D_SOMBRA_DW);
    bool tem_cmpx = false;
    for (uint32_t i = 0; i < n; i++) if (w[i] == (0x7C000000u | 0x51u << 17 | 11u << 9 | 12u)) tem_cmpx = true;   /* v_cmpx_lt_f32 s12, v11 */
    OK(tem_cmpx, "alfa > ref se monta como v_cmpx_lt_f32 ref, alfa");
    OK(!gcn3d_ps(w, GCN3D_SOMBRA_DW, 0x80u, 0) && !gcn3d_ps(w, GCN3D_SOMBRA_DW, GCN3D_PS_TEX | GCN3D_PS_COMB, 0) && !gcn3d_ps(w, GCN3D_SOMBRA_DW, 0, 8) && !gcn3d_ps(w, 8, GCN3D_PS_TEX, 0) && !gcn3d_vs(w, GCN3D_SOMBRA_DW, 2), "variantes que no existen o no caben: 0");
    n = gcn3d_vs(w, GCN3D_SOMBRA_DW, GCN3D_VS_V1);
    /* buffer_load_format_xyzw v[1:4], v0, s[0:3], 0 idxen = E00C2000 80000100 (el de las pruebas de MC de LLVM con otros registros). */
    OK(n > 9u && w[0] == 0xE00C2000u && w[1] == 0x80000100u && w[2] == 0xE00C2010u && w[3] == 0x80010500u && w[8] == 0xBF8C0F70u && w[9] == 0x7E224504u,
       "el VS: las cargas con formato, s_waitcnt y v_rcp_f32 v17, v4 (%x %x %x %x %x %x)", w[0], w[1], w[2], w[3], w[8], w[9]);

    /* 3. Los descriptores. */
    uint32_t d[8];
    gcn3d_vdesc(d, 0xF412345678ull, 96, 32, GCN3D_FMT_BGRA8);
    OK(d[0] == 0x12345678u && d[1] == (0xF4u | 32u << 16) && d[2] == 96u && d[3] == (6u | 5u << 3 | 4u << 6 | 7u << 9 | 10u << 15), "V# de colores");
    gcn3d_tdesc(d, 0xF400123400ull, 100, 50, 128);
    OK(d[0] == 0xF4001234u && d[1] == (10u << 20) && (d[2] & 0x0FFFFFFFu) == (99u | 49u << 14) && (d[3] >> 28) == 9u && d[4] == 127u << 13, "T#");
    gcn3d_sdesc(d, 0, 1, true, false);
    OK((d[0] & 0x1FFu) == (0u | 2u << 3 | 2u << 6) && ((d[2] >> 20) & 0xFu) == 1u, "S#");

    /* 4. La escena de la autoprueba, píxel a píxel. */
    gcn3d_cena_res_t r;
    cena(0, &r, px);
    OK(!gpu_erros, "la GPU de software acepta la escena: %s", gpu_erro);
    OK(r.bem && r.iguais == GCN3D_CENA_PX, "la escena sale igual que la referencia (%u distintos; el primero en %u,%u: %x por %x)", r.diferentes, r.x, r.y, r.lido, r.esperado);
    OK(n_draws == GCN3D_CENA_DESENHOS + 1u, "un DRAW por dibujo y el borrado (%u)", n_draws);
    OK(px[0] != GCN3D_CENA_FUNDO && px[63 * 64 + 63] == 0xC00000u && px[32 * 64 + 40] == 0x00C000u && px[20 * 64 + 20] != 0x00C000u, "muestras de la escena");
    printf("escena: %u pixeles iguales, %u invocaciones del PS, %u palabras en el ultimo lote\n", r.iguais, ps_px, lt.n);
    static const char *const que[7] = { "", "sin Z", "sin mezcla", "sin textura", "sin la prueba de alfa", "sin niebla", "con la textura reflejada" };
    static const int zona[7] = { 0, 0, 3, 0, 4, 6, 0 };   /* la zona de la referencia donde se nota */
    for (int q = 1; q <= 6; q++) {
        cena(q, &r, px);
        OK(!gpu_erros, "la escena %s no da errores de la GPU: %s", que[q], gpu_erro);
        OK(!r.bem && r.por_zona[zona[q]] > 30u, "la escena %s NO pasa y falla en su zona (%u distintos, %u en la zona %d)", que[q], r.diferentes, r.por_zona[zona[q]], zona[q]);
    }
    char l[33];
    gcn3d_cena_linha(px, 0, l);
    OK(strchr(l, 'X') && strlen(l) == 32, "el mapa marca lo distinto");

    /* 5. Vértices v2: textura bilineal modulada, perspectiva (rhw distinto de 1), sustituir, alfa de la textura. */
    static uint32_t v2[6 * 22];
    uint32_t tb[4] = { 0xFF0000FFu, 0xFF00FF00u, 0x80FF0000u, 0x40FFFFFFu };   /* 2x2: azul, verde / rojo (alfa 128), blanco (alfa 64) */
    gcn3d_estado_t e;
    iniciar(128, 96, 16);
    por_textura(tb, 2, 2);
    limpar(0xFF101010u, true);
    memset(&e, 0, sizeof e);
    e.mascara_cor = 0xF; e.ps = GCN3D_PS_TEX;
    quad2(v2, 0, 0, 64, 64, 0x3F000000u, 0x3F000000u, 0xFF808080u, 0);   /* rhw 0,5 en todos: la perspectiva no cambia nada */
    desenhar(&e, 2, 2, 1u | 1u << 2, v2, 6, GCN3D_VS_V2);
    e.ps = GCN3D_PS_TEX | GCN3D_PS_SUBST | GCN3D_PS_SUBST_A | GCN3D_PS_ALFA; e.func_alfa = 6; e.ref_alfa_f = gcn3d_f_razao(100, 255);   /* alfa >= 100 */
    quad2(v2, 64, 0, 128, 64, 0x3F000000u, 0x3F800000u, 0xFF000000u, 0);
    desenhar(&e, 2, 2, 1u | 1u << 2, v2, 6, GCN3D_VS_V2);
    e.ps = GCN3D_PS_TEX | GCN3D_PS_PREV_A; e.tijera = true; e.tx = 8; e.ty = 72; e.tl = 16; e.ta = 8; e.mascara_cor = 0x5;   /* solo R y B */
    quad2(v2, 0, 64, 64, 96, 0x3F000000u, 0x3F800000u, 0xFFFFFFFFu, 0x00004000u);
    desenhar(&e, 2, 2, 1u | 1u << 2 | 16u | 32u, v2, 6, GCN3D_VS_V2);
    correr(px);
    OK(!gpu_erros, "la GPU de software acepta los dibujos v2: %s", gpu_erro);
    OK(perto(px[16 * 128 + 16], 0x000080u, 2) && perto(px[16 * 128 + 48], 0x008000u, 2) && perto(px[48 * 128 + 16], 0x800000u, 2) && perto(px[48 * 128 + 48], 0x808080u, 2),
       "v2 modular: los cuatro texels por el gris del vertice (%x %x %x %x)", px[16 * 128 + 16], px[16 * 128 + 48], px[48 * 128 + 16], px[48 * 128 + 48]);
    OK(px[16 * 128 + 80] == 0x0000FFu && px[16 * 128 + 112] == 0x00FF00u && px[48 * 128 + 80] == 0xFF0000u && px[48 * 128 + 112] == 0x101010u,
       "v2 sustituir con alfa de la textura >= 100: el blanco de alfa 64 no sale (%x %x %x %x)", px[16 * 128 + 80], px[16 * 128 + 112], px[48 * 128 + 80], px[48 * 128 + 112]);
    OK(px[70 * 128 + 12] == 0x101010u && px[76 * 128 + 4] == 0x101010u && px[76 * 128 + 30] == 0x101010u && (px[76 * 128 + 12] & 0x00FF00u) == 0x001000u &&
       px[76 * 128 + 12] != 0x101010u, "tijera y mascara de color (%x %x)", px[70 * 128 + 12], px[76 * 128 + 12]);

    /* 5b. La combinación general de una unidad (gpu3d v2): cada función con sus argumentos, operandos y escala, contra la
     * cuenta hecha aquí con float. Texel (r g b a) = (0,25 0,5 0,75 0,5), color del vértice (0,5 0,25 1 0,75), constante
     * (1 0,5 0 0,25). */
    {
        static const struct { uint8_t f, esc, ft[3], op[3]; } casos[] = {
            { GCN3D_CB_MODULAR, 2, { 0, 2, 0 }, { 0, 0, 0 } },      /* lo de Cube: textura x primaria x 2 */
            { GCN3D_CB_MODULAR, 4, { 0, 3, 0 }, { 0, 0, 0 } },
            { GCN3D_CB_SOMAR, 1, { 0, 1, 0 }, { 0, 0, 0 } },
            { GCN3D_CB_SOMAR_S, 1, { 0, 2, 0 }, { 1, 0, 0 } },
            { GCN3D_CB_INTERP, 1, { 0, 2, 1 }, { 0, 0, 2 } },
            { GCN3D_CB_SUBTRAIR, 2, { 2, 0, 0 }, { 0, 3, 0 } },
            { GCN3D_CB_SUBST, 1, { 1, 0, 0 }, { 0, 0, 0 } },
            { GCN3D_CB_SUBST, 1, { 0, 0, 0 }, { 2, 0, 0 } },
        };
        const float tex[4] = { 0.25f, 0.5f, 0.75f, 0.5f }, pri[4] = { 0.5f, 0.25f, 1.0f, 0.75f }, con[4] = { 1.0f, 0.5f, 0.0f, 0.25f };
        uint32_t t1[1] = { 0x8040807Fu | 0x00000040u };   /* a 0x80, r 0x40, g 0x80, b 0xBF */
        t1[0] = 0x804080BFu;
        for (unsigned q = 0; q < sizeof casos / sizeof casos[0]; q++) {
            iniciar(64, 64, 0);
            por_textura(t1, 1, 1);
            limpar(0xFF000000u, false);
            memset(&e, 0, sizeof e);
            e.mascara_cor = 0xF; e.ps = GCN3D_PS_TEX | GCN3D_PS_COMB;
            e.comb.rgb_func = casos[q].f; e.comb.rgb_esc = casos[q].esc; e.comb.a_func = GCN3D_CB_SUBST; e.comb.a_esc = 1;
            for (int i = 0; i < 3; i++) { e.comb.rgb_f[i] = casos[q].ft[i]; e.comb.rgb_o[i] = casos[q].op[i]; e.comb.a_f[i] = 2; e.comb.a_o[i] = 2; }
            e.comb.constante = 0x40FF8000u;
            OK(gcn3d_comb_normalizar(&e.comb), "la combinacion %u vale", q);
            quad2(v2, 0, 0, 64, 64, 0x3F000000u, 0x3F800000u, 0xBF8040FFu, 0);
            desenhar(&e, 1, 1, 1u | 1u << 2, v2, 6, GCN3D_VS_V2);
            correr(px);
            uint32_t esp = 0;
            for (int c = 0; c < 3; c++) {
                float a[3], r;
                for (int i = 0; i < 3; i++) {
                    const float *s = casos[q].ft[i] == 0 ? tex : casos[q].ft[i] == 1 ? con : pri;
                    a[i] = casos[q].op[i] >= 2 ? s[3] : s[c];
                    if (casos[q].op[i] & 1) a[i] = 1.0f - a[i];
                }
                switch (casos[q].f) {
                case GCN3D_CB_SUBST: r = a[0]; break; case GCN3D_CB_MODULAR: r = a[0] * a[1]; break; case GCN3D_CB_SOMAR: r = a[0] + a[1]; break;
                case GCN3D_CB_SOMAR_S: r = a[0] + a[1] - 0.5f; break; case GCN3D_CB_INTERP: r = a[0] * a[2] + a[1] * (1 - a[2]); break;
                default: r = a[0] - a[1]; break;
                }
                r = sat(r * (float)casos[q].esc);
                esp |= (uint32_t)(r * 255.0f + 0.5f) << (16 - 8 * c);
            }
            OK(!gpu_erros && perto(px[32 * 64 + 32], esp, 3), "combinacion %u (funcion %u, escala %u): %x, esperado %x (%s)", q, casos[q].f, casos[q].esc, px[32 * 64 + 32], esp, gpu_erro);
        }
        gcn3d_comb_t mal = { 6, 0, 1, 1, { 0 }, { 0 }, { 0 }, { 2, 2, 2 }, 0 };
        OK(!gcn3d_comb_normalizar(&mal), "DOT3 no es una combinacion admitida");
        mal.rgb_func = 1; mal.rgb_esc = 3;
        OK(!gcn3d_comb_normalizar(&mal), "escala 3: no");
    }

    /* 6. Las ocho funciones de Z (sobre un fondo a z 0,5) y las de alfa (alfa 128 contra 128). */
    for (uint32_t f = 0; f < 8; f++) {
        static uint32_t q1[48];
        iniciar(64, 64, f & 1 ? 24 : 16);
        limpar(0xFF000000u, true);
        memset(&e, 0, sizeof e);
        e.mascara_cor = 0xF; e.z_teste = e.z_escrita = true; e.z_func = 7;
        const uint32_t zs[3] = { 0x3E800000u, 0x3F000000u, 0x3F400000u };
        for (int i = 0; i < 6; i++) { uint32_t *p = q1 + i * 8; p[0] = (i == 1 || i >= 4) ? 0x42800000u : 0; p[1] = (i == 2 || i == 3 || i == 5) ? 0x42800000u : 0; p[2] = zs[1]; p[3] = 0x3F800000u; p[4] = 0xFF000040u; p[5] = p[6] = p[7] = 0; }
        desenhar(&e, 0, 0, 0, q1, 6, GCN3D_VS_V1);
        e.z_func = (uint8_t)f; e.z_escrita = false;
        for (int k = 0; k < 3; k++) {   /* tres franjas: z menor, igual y mayor */
            for (int i = 0; i < 6; i++) { uint32_t *p = q1 + i * 8; p[0] = gcn3d_f_razao((uint32_t)(k * 16 + ((i == 1 || i >= 4) ? 16 : 0)), 1); p[2] = zs[k]; p[4] = 0xFFFF0000u; }
            desenhar(&e, 0, 0, 0, q1, 6, GCN3D_VS_V1);
        }
        correr(px);
        bool m = px[8 * 64 + 8] == 0xFF0000u, ig = px[8 * 64 + 24] == 0xFF0000u, ma = px[8 * 64 + 40] == 0xFF0000u;
        static const uint8_t esp[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };   /* bits: menor 4, igual 2, mayor 1 */
        OK(!gpu_erros && (uint32_t)(m << 2 | ig << 1 | ma) == esp[f], "funcion de Z %u: pasan menor %d, igual %d, mayor %d (%s)", f, m, ig, ma, gpu_erro);
    }

    /* 6b. La invalidación de la caché de instrucciones tras escribir un sombreador (745 G3: ondas con el PS viejo). */
    gcn_pm4_iniciar(&lt, lote, 8192);
    OK(gcn3d_invalidar_sombras(&lt) && lt.n == GCN3D_INV_DW && lt.p[0] == GCN_PM4(GCN_PM4_SURFACE_SYNC, 3) && lt.p[1] == 0x28000000u && lt.p[2] == 0xFFFFFFFFu,
       "SURFACE_SYNC con SH_ICACHE y SH_KCACHE");

    /* 7. Lo que no vale se rechaza sin escribir de más. */
    gcn3d_alvo_t mal = alvo;
    gcn_pm4_iniciar(&lt, lote, 8192);
    mal.passo_px = 100; OK(!gcn3d_alvo(&lt, &mal) && lt.erro, "destino con el paso sin alinear: no");
    gcn_pm4_iniciar(&lt, lote, 8192);
    mal = alvo; mal.larg = mal.passo_px + 1; OK(!gcn3d_alvo(&lt, &mal), "destino mas ancho que su bufer: no");
    gcn_pm4_iniciar(&lt, lote, 8192);
    OK(!gcn3d_desenho(&lt, MC0, 4, 0) && !lt.n, "vertices que no son multiplo de 3: no");
    gcn_pm4_iniciar(&lt, lote, 4);
    OK(!gcn3d_base(&lt) && lt.erro, "sin sitio: error, no desborde");
    /* La tijera nunca sale del destino. */
    gcn_pm4_iniciar(&lt, lote, 8192);
    memset(&e, 0, sizeof e);
    e.tijera = true; e.tx = 60; e.ty = 60; e.tl = 5000; e.ta = 5000;
    gcn3d_progs_t pr = { MC0, MC0 + 512 };
    OK(gcn3d_estado(&lt, &alvo, &e, &pr, 0), "estado con una tijera enorme");
    bool dentro = false;
    for (uint32_t i = 0; i + 3 < lt.n; i++)
        if (lt.p[i] == GCN_PM4(GCN_PM4_SET_CONTEXT_REG, 2) && lt.p[i + 1] == 0x94u) dentro = lt.p[i + 3] == (alvo.alt << 16 | alvo.larg);
    OK(dentro, "la tijera se recorta al destino");

    printf("gcn_3d_unidad (3D de base de Carrizo con una GPU de software): %s (%d fallos)\n", falhas ? "FALLOS" : "todo bien", falhas);
    return falhas ? 1 : 0;
}
