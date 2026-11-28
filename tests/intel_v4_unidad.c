// SPDX-License-Identifier: GPL-2.0-or-later
/* intel_v4_unidad.c - prueba en el PC de lo de gpu3d v4 en Intel (D518) que vive en kernel/dispositivos/intel9_3d_pacotes.c:
 *
 *   comprobador   i4v4_validar acepta un programa mínimo bien formado (Gen9 y Gen12) y rechaza lo peligroso: SEND a otra
 *                 función (memoria), descriptor extendido, EOT que no es la última o desde menos de g112, regiones fuera
 *                 de g0-g127, direccionamiento indirecto, destino en a0/IP, saltos fuera del programa, compactadas,
 *                 cabeceras que no cuadran;
 *   lote          una tanda con destino v4 (con Z y esténcil, y sin ellos: Z nulo) y varios dibujos v4 y uno de v1 en
 *                 medio: se recorre entera con las longitudes de las órdenes y sin errores, en Gen9 y Gen12;
 *   conversiones  i4_f_de_double, i4_unorm8, i4_fator, i4_cmp e i4_vista.
 *
 * gcc -DINTEL9_ANFITRION -I kernel/inc tests/intel_v4_unidad.c kernel/dispositivos/intel9_3d_pacotes.c */
#include <stdio.h>
#include <string.h>
#include "intel9_3d.h"

static int falhas, total;
#define VERIFICA(c, ...) do { total++; if (!(c)) { falhas++; printf("FALLO: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void bits(uint32_t *w, unsigned hi, unsigned lo, uint32_t v)
{
    for (unsigned b = lo; b <= hi; b++) {
        uint32_t m = 1u << (b & 31u);
        if ((v >> (b - lo)) & 1u) w[b >> 5] |= m; else w[b >> 5] &= ~m;
    }
}

/* ------------------------------------------------------------------ programas a mano */
static uint8_t blob[4096];
static uint32_t *cod;

static int prog(int gen, int tipo, int ninst)
{
    i4v4_cab_t *c = (i4v4_cab_t *)blob;
    memset(blob, 0, sizeof blob);
    c->magia = I4V4_MAGIA; c->versao = I4V4_VERSAO; c->tipo = (unsigned)tipo; c->gen = (unsigned)gen; c->ninst = (unsigned)ninst;
    c->grf_ent = tipo ? 4 : 2; c->grf_max = 128;
    if (!tipo) { c->nvary = 0; c->nranuras = 2; }
    cod = (uint32_t *)(blob + sizeof *c);
    return (int)sizeof *c + 16 * ninst + 4;
}

/* MOV(8) g10:F <- g20 (Gen9 o Gen12) */
static void mov(int gen, uint32_t *w, int d, int s)
{
    memset(w, 0, 16);
    if (gen >= 12) {
        bits(w, 6, 0, 97); bits(w, 15, 8, 1); bits(w, 18, 16, 3);
        bits(w, 39, 36, 0xA); bits(w, 50, 50, 1); bits(w, 49, 48, 1); bits(w, 63, 56, (uint32_t)d);
        bits(w, 43, 40, 0xA); bits(w, 66, 66, 1); bits(w, 79, 72, (uint32_t)s); bits(w, 65, 64, 1); bits(w, 83, 81, 3); bits(w, 87, 84, 4);
    } else {
        bits(w, 6, 0, 1); bits(w, 23, 21, 3);
        bits(w, 36, 35, 1); bits(w, 40, 37, 7); bits(w, 60, 53, (uint32_t)d); bits(w, 62, 61, 1);
        bits(w, 42, 41, 1); bits(w, 46, 43, 7); bits(w, 76, 69, (uint32_t)s); bits(w, 81, 80, 1); bits(w, 84, 82, 3); bits(w, 88, 85, 4);
    }
}
/* el RT write con EOT desde g120 (fragmentos) */
static void rt(int gen, uint32_t *w, int src)
{
    uint32_t desc = i9_desc_rt_simd8(0);
    memset(w, 0, 16);
    if (gen >= 12) {
        bits(w, 6, 0, 50); bits(w, 15, 8, 1); bits(w, 18, 16, 3); bits(w, 34, 34, 1);
        bits(w, 66, 66, 1); bits(w, 79, 72, (uint32_t)src); bits(w, 95, 92, 5);
        bits(w, 123, 122, desc >> 30); bits(w, 71, 67, desc >> 25); bits(w, 55, 51, desc >> 20); bits(w, 121, 113, desc >> 11); bits(w, 91, 81, desc);
    } else {
        bits(w, 6, 0, 50); bits(w, 23, 21, 3); bits(w, 27, 24, 5);
        bits(w, 40, 37, 2); bits(w, 62, 61, 1); bits(w, 42, 41, 1); bits(w, 46, 43, 7); bits(w, 76, 69, (uint32_t)src);
        bits(w, 90, 89, 3); w[3] = desc | 0x80000000u;
    }
}

static void comprobador(int gen)
{
    char m[96];
    int n = prog(gen, 1, 2);
    mov(gen, cod, 10, 20); rt(gen, cod + 4, 120);
    VERIFICA(i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: un programa minimo se acepta (%s)", gen, m);
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 0, gen, m, sizeof m), "Gen%d: la etapa equivocada se rechaza", gen);
    VERIFICA(!i4v4_validar(blob, (unsigned)n - 4, 1, gen, m, sizeof m), "Gen%d: el tamano equivocado se rechaza", gen);
    /* SEND al puerto de datos (escribiría en la memoria) */
    rt(gen, cod + 4, 120);
    if (gen >= 12) bits(cod + 4, 95, 92, 10); else bits(cod + 4, 27, 24, 10);
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: SEND al puerto de datos rechazado", gen);
    /* descriptor extendido */
    rt(gen, cod + 4, 120);
    if (gen >= 12) bits(cod + 4, 103, 99, 1); else bits(cod + 4, 67, 64, 1);
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: SEND con descriptor extendido rechazado", gen);
    /* EOT desde g100 */
    rt(gen, cod + 4, 100);
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: EOT desde menos de g112 rechazado", gen);
    /* RT write en otra superficie */
    rt(gen, cod + 4, 120);
    if (gen >= 12) bits(cod + 4, 91, 81, i9_desc_rt_simd8(3) & 0x7FFu); else cod[4 + 3] = i9_desc_rt_simd8(3) | 0x80000000u;
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: RT write a otra superficie rechazado", gen);
    rt(gen, cod + 4, 120);
    /* región fuera de los GRF: dst g127 con <hs 4> */
    mov(gen, cod, 127, 20);
    if (gen >= 12) bits(cod, 49, 48, 3); else bits(cod, 62, 61, 3);
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: destino fuera de g127 rechazado", gen);
    /* fuente fuera: g127 con <8;8,2> */
    mov(gen, cod, 10, 127);
    if (gen >= 12) bits(cod, 65, 64, 2); else bits(cod, 81, 80, 2);
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: fuente fuera de g127 rechazada", gen);
    /* direccionamiento indirecto */
    mov(gen, cod, 10, 20);
    if (gen >= 12) bits(cod, 80, 80, 1); else bits(cod, 79, 79, 1);
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: fuente indirecta rechazada", gen);
    /* destino en a0 (ARF 0x10) */
    mov(gen, cod, 0x10, 20);
    if (gen >= 12) bits(cod, 50, 50, 0); else bits(cod, 36, 35, 0);
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: destino en a0 rechazado", gen);
    /* compactada */
    mov(gen, cod, 10, 20); bits(cod, 29, 29, 1);
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: compactada rechazada", gen);
    /* un salto fuera del programa */
    memset(cod, 0, 16); bits(cod, 6, 0, 39);
    if (gen >= 12) bits(cod, 18, 16, 3); else bits(cod, 23, 21, 3);
    cod[3] = (uint32_t)-64;
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: WHILE fuera del programa rechazado", gen);
    /* la EOT que no es la última */
    n = prog(gen, 1, 3);
    rt(gen, cod, 120); mov(gen, cod + 4, 10, 20); rt(gen, cod + 8, 120);
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: dos EOT rechazados", gen);
    /* cabecera: más entradas de las que caben */
    n = prog(gen, 1, 2); mov(gen, cod, 10, 20); rt(gen, cod + 4, 120);
    ((i4v4_cab_t *)blob)->npush = 40;
    VERIFICA(!i4v4_validar(blob, (unsigned)n, 1, gen, m, sizeof m), "Gen%d: demasiadas constantes rechazadas", gen);
}

/* ------------------------------------------------------------------ una tanda con dibujos v4 */
static uint32_t cmd[16384], est[16384];

static int recorrer(const uint32_t *b, int n, int *ordenes)
{
    int i = 0;
    *ordenes = 0;
    while (i < n) {
        uint32_t h = b[i], tipo = h >> 29;
        int len;
        if ((h >> 16) == 0x6904u) len = 1;                                   /* PIPELINE_SELECT: la máscara va en los bits bajos */
        else if (tipo == 3) len = (int)(h & 0xFFu) + 2;
        else if (tipo == 0) {
            uint32_t op = (h >> 23) & 0x3Fu;
            len = op == 0x22u ? (int)(h & 0xFFu) + 2 : 1;                 /* MI_LOAD_REGISTER_IMM; el resto, de una palabra */
            if (op != 0 && op != 0x22u && op != 0x0Au) return -1;
        } else return -1;
        i += len;
        (*ordenes)++;
    }
    return i == n ? 0 : -1;
}

static void lote(int gen, int com_z)
{
    i9_lote_cfg_t c;
    memset(&c, 0, sizeof c);
    c.gen = gen; c.base = 0x100000; c.marca_ggtt = 0x110200; c.marca = 7; c.scratch = 0x111000; c.k_cor = 0x42000; c.k_tex = 0x42800;
    c.cor = 0x20000000; c.cor_passo = i9_passo_cor(300); c.larg = 300; c.alt = 200; c.cor_mocs = 1;
    c.zbits = 24;
    if (com_z) {
        c.z = 0x20100000; c.z_passo = i9_passo_z(300, 24);
        c.est = 0x20200000; c.est_passo = gen >= 12 ? i9_passo_est12(300) : i9_passo_est(300);
    }
    c.vb = 0x163000; c.vb_bytes = 0x42000;
    i9_lote_t l;
    int r = i9_lote_abrir(&l, &c, cmd, 16384, est, 0, 0x8000);
    VERIFICA(r == 0, "Gen%d (Z %d): el lote v4 se abre", gen, com_z);
    static i4v4_cab_t vs, ps;
    memset(&vs, 0, sizeof vs); memset(&ps, 0, sizeof ps);
    vs.tipo = 0; vs.npush = 8; vs.natrib = 3; vs.nvary = 5; vs.nranuras = 8; vs.namost = 1; vs.grf_ent = 2;
    ps.tipo = 1; ps.npush = 2; ps.nvary = 7; ps.namost = 3; ps.cubo = 2; ps.flags = I4V4_F_KILL | I4V4_F_ZW; ps.grf_ent = 6;
    static i9_des4_t d;
    memset(&d, 0, sizeof d);
    d.vs = &vs; d.ps = &ps; d.k_vs = 0x1FF00000; d.k_ps = 0x1FF00400; d.cst_vs = 0x20300000; d.cst_ps = 0x20300100;
    d.n_atr = 3;
    for (int k = 0; k < 3; k++) d.at[k] = (i9_atr4_t){ 0x20400000u + 0x1000u * (uint32_t)k, 1024, (uint32_t)(4 * (k + 1)), (uint8_t)(k + 1) };
    d.tv[0] = (i9_tex4_t){ 0x20500000, 256, 64, 64, 7, 0, 0, 1, 2, 1, 0, 0 };
    for (int i = 0; i < 3; i++) d.tf[i] = (i9_tex4_t){ 0x20600000u + 0x100000u * (uint32_t)i, 256, 32, 32, 6, (uint8_t)(i == 1), 64, 1, 1, 1, 2, 1 };
    d.topologia = 4; d.n = 36; d.mocs = 1; d.mez = 1; d.f_orig = 3; d.f_dest = 0x13; d.f_orig_a = 1; d.f_dest_a = 0x11; d.mascara = 15;
    d.z_on = (uint8_t)com_z; d.z_func = 2; d.z_escrita = 1;
    d.est[0] = (i9_est4_t){ (uint8_t)com_z, 7, 1, 255, 255, 0, 0, 2 }; d.est[1] = d.est[0];
    d.cull = 3; d.off_on = 1; d.off_fator = 0x3F800000; d.off_unid = 0x40000000;
    i4_vista(0, 0, 300, 200, 0x3F000000, 0x3F000000, d.vp);
    for (int k = 0; k < 6; k++) {
        if (k == 3) {   /* un dibujo de v1 (lo que hace la limpieza) en medio */
            i9_desenho_t v1;
            memset(&v1, 0, sizeof v1);
            v1.formato = I9_FMT_V1; v1.k_ps = 0x42000; v1.mascara = 15; v1.f_orig = 1; v1.f_dest = 0x11;
            VERIFICA(i9_lote_desenho(&l, &v1, 0, 6) == 0, "Gen%d: dibujo de v1 entre los v4", gen);
        }
        d.ib = (k & 1) ? 0x20700000 : 0; d.ib_bytes = 72; d.ib_tam = 2;
        d.topologia = (uint8_t)(4 + k % 3);
        if (k == 4) { vs.nranuras = 10; vs.nvary = 8; ps.nvary = 8; }   /* entradas de la URB más grandes */
        VERIFICA(i9_lote_desenho4(&l, &d) == 0, "Gen%d (Z %d): dibujo v4 %d", gen, com_z, k);
    }
    int n = i9_lote_fechar(&l), ord = 0;
    VERIFICA(n > 0 && !l.erro, "Gen%d (Z %d): el lote se cierra (%d)", gen, com_z, n);
    VERIFICA(n > 0 && recorrer(cmd, n, &ord) == 0, "Gen%d (Z %d): la tanda se recorre entera (%d ordenes)", gen, com_z, ord);
    VERIFICA(l.v4_desenhos == 6 && l.urb_tam == 2, "Gen%d: 6 dibujos v4 y la URB de 192 bytes (%d, %u)", gen, l.v4_desenhos, l.urb_tam);
    /* sin Z, un dibujo con Z se rechaza */
    if (!com_z) {
        i9_des4_t e = d;
        e.z_on = 1;
        VERIFICA(i9_lote_desenho4(&l, &e) != 0, "Gen%d: Z sin búfer de Z rechazado", gen);
    }
}

static void conversiones(void)
{
    VERIFICA(i4_f_de_double(0, 0x3FF00000u) == 0x3F800000u, "double 1.0");
    VERIFICA(i4_f_de_double(0, 0x3FE00000u) == 0x3F000000u, "double 0.5");
    VERIFICA(i4_f_de_double(0, 0) == 0, "double 0");
    VERIFICA(i4_f_de_double(0x9999999Au, 0x3FB99999u) == 0x3DCCCCCDu, "double 0.1 -> float 0.1 (redondeo)");
    VERIFICA(i4_unorm8(0x3F800000u) == 255 && i4_unorm8(0) == 0 && i4_unorm8(0x3F000000u) == 128 && i4_unorm8(0xBF800000u) == 0, "unorm8");
    VERIFICA(i4_fator(0) == 0x11 && i4_fator(1) == 1 && i4_fator(7) == 0x13 && i4_fator(10) == 7 && i4_fator(13) == 0x18 && i4_fator(15) == -1, "factores");
    VERIFICA(i4_cmp(0) == 1 && i4_cmp(7) == 0 && i4_cmp(1) == 2, "comparaciones");
    uint32_t vp[6];
    i4_vista(10, 20, 300, 200, 0x3F000000, 0x3F000000, vp);
    VERIFICA(vp[0] == 0x43160000u && vp[1] == 0x42C80000u && vp[3] == 0x43200000u && vp[4] == 0x42F00000u, "vista (%08x %08x %08x %08x)", vp[0], vp[1], vp[3], vp[4]);
}

int main(void)
{
    comprobador(9); comprobador(12);
    lote(9, 1); lote(9, 0); lote(12, 1); lote(12, 0);
    conversiones();
    printf("intel v4: %d comprobaciones, %d fallos\n", total, falhas);
    return falhas ? 1 : 0;
}
