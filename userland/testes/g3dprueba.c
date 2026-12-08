// SPDX-License-Identifier: GPL-2.0-or-later
/* g3dprueba - pruebas del 3D por la GPU con las llamadas de gpu3d v1 tal cual (INFO_GPU3D_OP), sin SaguiGL ni la SDL
 * (D638): lo que hace un juego 2D por la GPU (AoEN) y no cubre la autoprueba común.
 *   1. volver a subir una textura al mismo hueco y dibujarla enseguida (¿la GPU ve los píxeles nuevos o los viejos
 *      de su caché de texturas?), 32 veces;
 *   2. franjas anchas que no son potencia de 2 (1366 x 96; «g3dprueba ANCHO ALTO» cambia el destino) dibujadas por trozos, opacas y con mezcla, en un destino
 *      de 1366 x 768: arriba, en medio y abajo;
 *   3. muchas texturas grandes (páginas de 1024 x 1024) y franjas a la vez: qué contesta cada subida;
 *   4. cuánto tarda cada cosa: subir una página, 2000 rectángulos pequeños en lotes de 96 vértices, leer el cuadro.
 * Escribe una línea por prueba y «RESULTADO g3dprueba: BIEN|MAL». */
#include "sagui.h"

static int op(unsigned o, unsigned a, unsigned b, unsigned c, const void *p)
{
    gpu3d_pedido_t q;
    q.op = o; q.a = a; q.b = b; q.c = c; q.ptr = (unsigned)p; q.bytes = 0;
    return info_sistema(INFO_GPU3D_OP, &q, sizeof q);
}

/* Sin coma flotante (los programas van con -mgeneral-regs-only): los bits del float de num/den, con 16 bits de fracción. */
static unsigned fr(unsigned num, unsigned den)
{
    unsigned q = (num << 16) / den, e = 31;
    if (!q) return 0;
    while (!(q >> e)) e--;
    unsigned m = e > 23 ? q >> (e - 23) : q << (23 - e);
    return ((127u + e - 16u) << 23) | (m & 0x7FFFFFu);
}
#define FI(n) fr((unsigned)(n), 1)

/* Coordenadas en píxeles (enteros); u y v ya en bits de float. */
static int quad(unsigned x0, unsigned y0, unsigned x1, unsigned y1, unsigned u0, unsigned v0, unsigned u1, unsigned v1, unsigned cor)
{
    gpu3d_vert_t v[6];
    const unsigned xs[6] = { x0, x1, x0, x0, x1, x1 }, ys[6] = { y0, y0, y1, y1, y0, y1 }, us[6] = { u0, u1, u0, u0, u1, u1 }, vs[6] = { v0, v0, v1, v1, v0, v1 };
    for (int i = 0; i < 6; i++) {
        v[i].x = FI(xs[i]); v[i].y = FI(ys[i]); v[i].z = 0x3F000000u; v[i].rhw = 0x3F800000u;
        v[i].cor = cor; v[i].espec = 0; v[i].u = us[i]; v[i].v = vs[i];
    }
    return op(GPU3D_OP_TRIANGULOS, 6, 0, 0, v);
}

static int estado(int tex, int mezcla)
{
    gpu3d_estado_t e;
    e.flags = (tex >= 0 ? G3D_TEXTURA : 0) | (mezcla ? G3D_MEZCLA : 0);
    e.func_z = G3D_Z_SEMPRE; e.mez_orig = G3D_F_ALFA; e.mez_dest = G3D_F_UM_MENOS_ALFA; e.textura = (unsigned char)(tex >= 0 ? tex : 0);
    return op(GPU3D_OP_ESTADO, 0, 0, 0, &e);
}

static int perto(unsigned a, unsigned b)
{
    for (int s = 0; s < 24; s += 8) { int d = (int)((a >> s) & 255) - (int)((b >> s) & 255); if (d < -6 || d > 6) return 0; }
    return 1;
}

static int L = 1366, A = 768;   /* el destino (argumentos: ancho y alto) */

static unsigned franja_px(int x, int y, int k)
{
    return 0xFF000000u | (unsigned)(x * 255 / (L - 1)) << 16 | (unsigned)(y * 2) << 8 | (unsigned)(40 + 60 * k);
}

int principal(int argc, char **argv)
{
    int mal = 0;
    if (argc > 2 && (!texto_para_numero(argv[1], &L) || !texto_para_numero(argv[2], &A))) L = 0;
    if (L < 320 || L > 2048 || A < 240 || A > 2048) { imprimir("uso: g3dprueba [ancho alto]\n"); return 2; }
    unsigned *tela = aloca_zerado((unsigned)(L * A) * 4u), *tex = aloca_zerado(1024u * 1024u * 4u), *fj = aloca_zerado((unsigned)L * 96u * 4u);
    if (!tela || !tex || !fj) { imprimir("g3dprueba: sin memoria\n"); return 1; }
    int r = op(GPU3D_OP_ABRIR, (unsigned)L, (unsigned)A, 16, 0);
    if (r != 0) { imprimir("g3dprueba: el motor 3D no se abre (%d): no hay GPU o esta en uso\nRESULTADO g3dprueba: MAL\n", r); return 1; }

    /* 1. La misma textura, subida otra vez y dibujada enseguida. */
    int viejos = 0, otros = 0;
    unsigned ant = 0;
    for (int k = 0; k < 32; k++) {
        unsigned cor = 0xFF000000u | (unsigned)(k * 8) << 16 | (unsigned)(255 - k * 8) << 8 | (unsigned)((k * 37) & 255);
        for (int i = 0; i < 64 * 64; i++) tex[i] = cor;
        r = op(GPU3D_OP_TEXTURA, 0, 64, 64, tex);
        if (r == 0) r = estado(0, 0);
        if (r == 0) r = quad(0, 0, 256, 256, 0, 0, 0x3F800000u, 0x3F800000u, 0xFFFFFFFFu);
        if (r == 0) r = op(GPU3D_OP_LER, (unsigned)L, 0, 0, tela);
        if (r != 0) { imprimir("g3dprueba 1: la vuelta %d contesta %d\n", k, r); mal++; break; }
        unsigned p = tela[100 * L + 100];
        if (!perto(p, cor)) { if (k && perto(p, ant)) viejos++; else otros++; }
        ant = cor;
    }
    imprimir("g3dprueba 1 (resubir una textura y dibujarla): %d de 32 con los pixeles VIEJOS, %d con otra cosa: %s\n", viejos, otros, viejos || otros ? "MAL" : "bien");
    mal += viejos + otros;

    /* 2. Franjas de 1366 x 96 por trozos: arriba (opaca), en medio (con mezcla al 50 %) y abajo (opaca). */
    op(GPU3D_OP_LIMPAR, 1, 0x00101010, 0, 0);
    int rs[3];
    for (int k = 0; k < 3; k++) {
        for (int y = 0; y < 96; y++) for (int x = 0; x < L; x++) fj[y * L + x] = (franja_px(x, y, k) & 0x00FFFFFFu) | (k == 1 ? 0x80000000u : 0xFF000000u);
        rs[k] = op(GPU3D_OP_TEXTURA, (unsigned)(1 + k), (unsigned)L, 96, fj);
    }
    const int fy[3][2] = { { 0, 30 }, { A / 2 - 48, A / 2 + 48 }, { A - 150, A - 54 } };   /* en 768: 0-30, 336-432, 618-714 */
    for (int k = 0; k < 3; k++) {
        estado(1 + k, k == 1);
        /* dos trozos por franja, como las cajas de AoEN */
        unsigned a = (unsigned)(fy[k][1] - fy[k][0]);
        quad(0, (unsigned)fy[k][0], 300, (unsigned)fy[k][1], 0, 0, fr(300, (unsigned)L), fr(a, 96), 0xFFFFFFFFu);
        quad(300, (unsigned)fy[k][0], (unsigned)L, (unsigned)fy[k][1], fr(300, (unsigned)L), 0, 0x3F800000u, fr(a, 96), 0xFFFFFFFFu);
    }
    r = op(GPU3D_OP_LER, (unsigned)L, 0, 0, tela);
    int dif[3] = { 0, 0, 0 }, n = 0;
    for (int k = 0; k < 3 && r == 0; k++)
        for (int y = fy[k][0] + 1; y < fy[k][1] - 1; y += 3)
            for (int x = 1; x < L - 1; x += 7) {
                unsigned esp = franja_px(x, y - fy[k][0], k) & 0x00FFFFFFu, p = tela[y * L + x];
                if (k == 1) { unsigned m = 0; for (int s = 0; s < 24; s += 8) m |= ((((esp >> s) & 255) * 128 + 0x10 * 127 + 127) / 255) << s; esp = m; }
                n++;
                if (!perto(p, esp)) { if (!dif[k]) imprimir("g3dprueba 2: franja %d, primer pixel distinto en %d,%d: %x, esperado %x\n", k, x, y, p, esp); dif[k]++; }
            }
    imprimir("g3dprueba 2 (franjas de %dx96; subidas %d %d %d, leer %d): distintos arriba %d, en medio (mezcla) %d, abajo %d de %d; fuera %x: %s\n",
             L, rs[0], rs[1], rs[2], r, dif[0], dif[1], dif[2], n, tela[(A / 4) * L + L / 2], r || dif[0] || dif[1] || dif[2] ? "MAL" : "bien");
    mal += (r != 0) + dif[0] + dif[1] + dif[2];

    /* 5. Borrar SOLO el Z (lo que hace Cube en cada cuadro): un rectángulo rojo a z 0,5; se borra el Z; uno verde a z 0,75
     * con «menor» tiene que salir (si el Z no se borró, se queda el rojo). Y borrar solo el color no toca el Z. */
    {
        gpu3d_estado_t e;
        gpu3d_vert_t v[6];
        const unsigned xs[6] = { 0, 200, 0, 0, 200, 200 }, ys[6] = { 0, 0, 200, 200, 0, 200 };
        op(GPU3D_OP_LIMPAR, 3, 0x00000000, 0, 0);
        e.flags = G3D_Z_TESTE | G3D_Z_ESCRITA; e.func_z = G3D_Z_MENOR; e.mez_orig = G3D_F_UM; e.mez_dest = G3D_F_ZERO; e.textura = 0;
        op(GPU3D_OP_ESTADO, 0, 0, 0, &e);
        for (int i = 0; i < 6; i++) { v[i].x = FI(xs[i]); v[i].y = FI(ys[i]); v[i].z = 0x3F000000u; v[i].rhw = 0x3F800000u; v[i].cor = 0xFFFF0000u; v[i].espec = 0; v[i].u = v[i].v = 0; }
        op(GPU3D_OP_TRIANGULOS, 6, 0, 0, v);
        op(GPU3D_OP_LIMPAR, 2, 0, 0, 0);
        for (int i = 0; i < 6; i++) { v[i].z = 0x3F400000u; v[i].cor = 0xFF00FF00u; }
        op(GPU3D_OP_TRIANGULOS, 6, 0, 0, v);
        r = op(GPU3D_OP_LER, (unsigned)L, 0, 0, tela);
        unsigned p1 = tela[100 * L + 100];
        op(GPU3D_OP_LIMPAR, 1, 0x00000040, 0, 0);
        for (int i = 0; i < 6; i++) { v[i].z = 0x3F600000u; v[i].cor = 0xFFFFFFFFu; }   /* z 0,875: detrás del verde, no debe salir */
        op(GPU3D_OP_TRIANGULOS, 6, 0, 0, v);
        op(GPU3D_OP_LER, (unsigned)L, 0, 0, tela);
        unsigned p2 = tela[100 * L + 100];
        int ok5 = r == 0 && perto(p1, 0x00FF00u) && perto(p2, 0x000040u);
        imprimir("g3dprueba 5 (borrar solo el Z y solo el color): tras borrar el Z, %x (esperado 00ff00; ff0000 = el Z no se borro); tras borrar el color, %x "
                 "(esperado 000040; ffffff = el Z se perdio): %s\n", p1, p2, ok5 ? "bien" : "MAL");
        mal += !ok5;
    }

    /* 6. gpu3d v2 (lo de Cube): una textura de 128x128 sobre un rectángulo de 256x256 (cada texel, 2x2 píxeles), con Z,
     * de cuatro formas: a) modular clásico; b) GL_COMBINE modular con escala 2; c) lo mismo con niebla (factor 255: no
     * cambia nada); d) clásico con niebla. El color del vértice es gris 0x80, así que con escala 2 sale el texel tal cual. */
    {
        static gpu3d_vert2_t w[6];
        gpu3d_capas_t cp;
        int tem2 = op(GPU3D_OP_CAPACIDADES, 0, 0, 0, &cp) == 0 && (cp.bits & G3D_CAP_V2);
        for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) tex[y * 128 + x] = 0xFF000000u | (unsigned)(x / 2 + 16) << 16 | (unsigned)(y / 2 + 16) << 8 | (unsigned)(((x ^ y) & 8) ? 0x60 : 0x20);
        op(GPU3D_OP_TEXTURA, 30, 128, 128, tex);
        static const char *const nome[4] = { "modular clasico", "COMBINE x2", "COMBINE x2 con niebla", "clasico con niebla" };
        for (int caso = 0; caso < 4 && tem2; caso++) {
            gpu3d_estado2_t e;
            unsigned char *pe = (unsigned char *)&e;
            for (unsigned i = 0; i < sizeof e; i++) pe[i] = 0;
            int comb = caso == 1 || caso == 2, neb = caso >= 2;
            e.versao = 2; e.flags = G3D2_Z_TESTE | G3D2_Z_ESCRITA | (neb ? G3D2_NEBLINA : 0); e.func_z = G3D_CMP_MENOR; e.mascara_cor = 15; e.unidades = 1;
            e.cor_neblina = 0x008098B2u;
            e.u[0].ativa = 1; e.u[0].vaga = 30; e.u[0].tipo = G3D_TEX_2D; e.u[0].filtro = 0; e.u[0].env_s = e.u[0].env_t = G3D_ENV_REPETIR; e.u[0].aniso = 1;
            e.u[0].rgb_func = e.u[0].alfa_func = G3D_CB_MODULAR; e.u[0].rgb_escala = (unsigned char)(comb ? 2 : 1); e.u[0].alfa_escala = 1;
            e.u[0].rgb_fonte[0] = G3D_FT_TEXTURA; e.u[0].rgb_fonte[1] = G3D_FT_ANTERIOR; e.u[0].alfa_fonte[0] = G3D_FT_TEXTURA; e.u[0].alfa_fonte[1] = G3D_FT_ANTERIOR;
            for (int i = 0; i < 3; i++) { e.u[0].rgb_opd[i] = G3D_OPD_COR; e.u[0].alfa_opd[i] = G3D_OPD_ALFA; }
            op(GPU3D_OP_LIMPAR, 3, 0x00000000, 0, 0);
            int re = op(GPU3D_OP_ESTADO2, 0, 0, 0, &e);
            const unsigned xs[6] = { 0, 256, 0, 0, 256, 256 }, ys[6] = { 0, 0, 256, 256, 0, 256 };
            for (int i = 0; i < 6; i++) {
                unsigned char *pw = (unsigned char *)&w[i];
                for (unsigned k = 0; k < sizeof w[i]; k++) pw[k] = 0;
                w[i].x = FI(xs[i]); w[i].y = FI(ys[i]); w[i].z = 0x3F000000u; w[i].rhw = 0x3F800000u; w[i].cor = comb ? 0xFF808080u : 0xFFFFFFFFu; w[i].espec = 0xFF000000u;
                w[i].tc[0][0] = xs[i] ? 0x3F800000u : 0; w[i].tc[0][1] = ys[i] ? 0x3F800000u : 0; w[i].tc[0][3] = 0x3F800000u;
            }
            int rt = op(GPU3D_OP_TRIANGULOS2, 6, 0, 0, w);
            r = op(GPU3D_OP_LER, (unsigned)L, 0, 0, tela);
            int d6 = 0, n6 = 0;
            unsigned px0 = 0, py0 = 0, pl = 0, pesp = 0;
            for (int y = 0; y < 256 && r == 0; y++)
                for (int x = 0; x < 256; x++) {
                    unsigned esp = tex[(y / 2) * 128 + x / 2] & 0x00FFFFFFu, p = tela[y * L + x];
                    n6++;
                    if (!perto(p, esp)) { if (!d6++) { px0 = (unsigned)x; py0 = (unsigned)y; pl = p; pesp = esp; } }
                }
            imprimir("g3dprueba 6%c (%s; estado %d, dibujo %d, leer %d): %d de %d pixeles distintos (el primero en %u,%u: %x, esperado %x): %s\n", 'a' + caso, nome[caso],
                     re, rt, r, d6, n6, px0, py0, pl, pesp, re > 0 || rt > 0 ? "el driver no lo admite" : d6 || r ? "MAL" : "bien");
            if (re <= 0 && rt <= 0) mal += d6 != 0;
            if (d6 && re <= 0) {   /* el mapa de lo distinto, un carácter por 8x8 */
                for (int by = 0; by < 32; by += 2) {
                    char l[33];
                    for (int bx = 0; bx < 32; bx++) { int m = 0; for (int yy = 0; yy < 16; yy++) for (int xx = 0; xx < 8; xx++) m += !perto(tela[(by * 8 + yy) * L + bx * 8 + xx], tex[((by * 8 + yy) / 2) * 128 + (bx * 8 + xx) / 2] & 0x00FFFFFFu); l[bx] = m == 0 ? '.' : m == 128 ? '#' : 'x'; }
                    l[32] = 0;
                    imprimir("g3dprueba 6%c:   %s\n", 'a' + caso, l);
                }
            }
        }
        op(GPU3D_OP_TEXTURA, 30, 0, 0, 0);
    }

    /* 3. Muchas texturas grandes: 12 páginas de 1024x1024 y 8 franjas. */
    int bem3 = 0, nao3 = 0, err3 = 0;
    for (int i = 0; i < 1024 * 1024; i++) tex[i] = 0xFF204060u;
    unsigned t0 = tempo_ms();
    for (int k = 0; k < 20; k++) {
        r = k < 12 ? op(GPU3D_OP_TEXTURA, (unsigned)(4 + k), 1024, 1024, tex) : op(GPU3D_OP_TEXTURA, (unsigned)(4 + k), (unsigned)L, 96, fj);
        if (r == 0) bem3++; else if (r > 0) nao3++; else err3++;
    }
    unsigned t1 = tempo_ms();
    imprimir("g3dprueba 3 (12 paginas de 1024x1024 y 8 franjas): %d subidas, %d «no cabe», %d errores, en %u ms\n", bem3, nao3, err3, t1 - t0);

    /* 4. Tiempos. */
    t0 = tempo_ms();
    for (int k = 0; k < 8; k++) op(GPU3D_OP_TEXTURA, 4, 1024, 1024, tex);
    t1 = tempo_ms();
    unsigned ms_pag = t1 - t0;
    estado(4, 1);
    static gpu3d_vert_t lote[96];
    t0 = tempo_ms();
    int quads = 0;
    for (int f = 0; f < 10; f++) {
        op(GPU3D_OP_LIMPAR, 1, 0, 0, 0);
        for (int b = 0; b < 125; b++) {
            for (int q = 0; q < 16; q++) {
                unsigned x = (unsigned)((b * 16 + q) * 13 % (L - 50)), y = (unsigned)((b * 16 + q) * 7 % (A - 50));
                const unsigned xs[6] = { x, x + 48, x, x, x + 48, x + 48 }, ys[6] = { y, y, y + 48, y + 48, y, y + 48 };
                for (int i = 0; i < 6; i++) {
                    gpu3d_vert_t *v = &lote[q * 6 + i];
                    v->x = FI(xs[i]); v->y = FI(ys[i]); v->z = 0x3F000000u; v->rhw = 0x3F800000u; v->cor = 0xFFFFFFFFu; v->espec = 0;
                    v->u = fr(xs[i], (unsigned)L); v->v = fr(ys[i], (unsigned)A);
                }
            }
            op(GPU3D_OP_TRIANGULOS, 96, 0, 0, lote);
            quads += 16;
        }
        op(GPU3D_OP_LER, (unsigned)L, 0, 0, tela);
    }
    t1 = tempo_ms();
    unsigned ms_cuadros = t1 - t0;
    t0 = tempo_ms();
    for (int f = 0; f < 20; f++) op(GPU3D_OP_LER, (unsigned)L, 0, 0, tela);
    t1 = tempo_ms();
    imprimir("g3dprueba 4 (tiempos): subir una pagina de 1024x1024: %u ms; 10 cuadros de 2000 rectangulos de 48x48 en lotes de 16, con su lectura: %u ms "
             "(%u ms por cuadro); leer el cuadro sin dibujar: %u ms cada vez\n", ms_pag / 8, ms_cuadros, ms_cuadros / 10, (t1 - t0) / 20);
    (void)quads;
    op(GPU3D_OP_FECHAR, 0, 0, 0, 0);
    imprimir("RESULTADO g3dprueba: %s\n", mal ? "MAL" : "BIEN");
    return mal ? 1 : 0;
}
