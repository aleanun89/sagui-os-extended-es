// SPDX-License-Identifier: GPL-2.0-or-later
/* r500_v4_unidad.c - prueba de unidad en el PC de gpu3d v4 en las Radeon R5xx (D490): kernel/dispositivos/r500_v4.h.
 *
 *   gcc -O1 -fno-builtin -Wall -Wno-builtin-declaration-mismatch -I kernel/inc -I kernel/dispositivos \
 *       -o r500_v4_unidad tests/r500_v4_unidad.c kernel/gui/gpu3d_mem.c -lm
 *   r500_v4_unidad [binarios.bin]
 *
 * binarios.bin: los programas que tradujo tests/sgl/es20_r500.c --blobs (todos los del corpus). Comprueba:
 *   1. el comprobador del kernel acepta todos esos programas y los dos propios de la limpieza, y rechaza los mismos con un
 *      bit cambiado donde no debe (control de flujo, relativo, registro fuera, LAST, dos constantes en el PVS...);
 *   2. la disposición de las texturas (niveles, caras, pasos alineados, NPOT con mipmaps rechazada);
 *   3. el montón: sin solapes ni fugas con altas y bajas al azar;
 *   4. el estado de un dibujo solo escribe registros del 3D y cuadra con la cabecera (RS, VAP, US);
 *   5. las tiras y los abanicos como listas de triángulos, con la paridad de GL;
 *   6. double -> float.
 * Usa las cabeceras del kernel: no incluye las de la libc y declara a mano lo que usa. */
#include "gpu3d.h"
#include "r500_v4.h"

int printf(const char *, ...);
typedef struct FILE FILE;
FILE *fopen(const char *, const char *);
unsigned long fread(void *, unsigned long, unsigned long, FILE *);
int fclose(FILE *);
void *malloc(unsigned long);
void free(void *);
void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *o, size_t n) { unsigned char *p = d; const unsigned char *q = o; while (n--) *p++ = *q++; return d; }
int memcmp(const void *a, const void *b, size_t n) { const unsigned char *x = a, *y = b; for (; n; n--, x++, y++) if (*x != *y) return *x - *y; return 0; }

static int falhas, feitas;
#define VER(c, ...) do { feitas++; if (!(c)) { falhas++; if (falhas < 25) { printf("FALLO: " __VA_ARGS__); printf("\n"); } } } while (0)
static uint32_t semente = 4242;
static uint32_t azar(uint32_t n) { semente = semente * 1664525u + 1013904223u; return (semente >> 8) % n; }

/* registros que una orden del estado v4 puede escribir: WAIT_UNTIL, la vista (0x1D98-0x1DAC) y el 3D (0x2000-0x4FFC) */
static int reg_ok(uint32_t r) { return r == R5_WAIT_UNTIL || (r >= 0x1D98 && r <= 0x1DAC) || (r >= 0x2000 && r <= 0x4FFC); }

static void provar_fila(const g3d_fila_t *f, const char *que)
{
    int bad = 0;
    for (uint32_t i = 0; i < f->n;) {
        uint32_t w = f->p[i];
        if ((w >> 30) != 0) { bad = 1; break; }   /* solo paquetes 0 en el estado */
        uint32_t reg = (w & 0x1FFFu) << 2, n = ((w >> 16) & 0x3FFFu) + 1u;
        for (uint32_t k = 0; k < n; k++) if (!reg_ok(reg + 4u * k)) bad = 1;
        i += 1 + n;
    }
    VER(!bad && !f->transbordou, "%s: solo registros del 3D y sin desbordar", que);
}

static void validar_ambos(const uint8_t *v, uint32_t nv, const uint8_t *fs, uint32_t nf, int esperado, const char *que)
{
    gpu3d_r5_prog_t hv, hf;
    char m[64] = "";
    int ok = r5v4_validar_vs(v, nv, &hv, m, sizeof m) && r5v4_validar_fs(fs, nf, &hf, m, sizeof m) && hv.ntc == hf.ntc;
    VER(ok == esperado, "%s: el comprobador %s (%s)", que, esperado ? "lo acepta" : "lo rechaza", m);
}

int main(int argc, char **argv)
{
    /* ---- 1. los programas de la limpieza */
    gpu3d_r5_prog_t hv, hf;
    uint32_t pv[12], pf[6];
    r5v4_prog_limpar(&hv, pv, &hf, pf);
    static uint8_t bv[64 + 48 + 1], bf[64 + 24 + 1];
    memcpy(bv, &hv, 64); memcpy(bv + 64, pv, 48); bv[112] = 0;
    memcpy(bf, &hf, 64); memcpy(bf + 64, pf, 24); bf[88] = 0;
    validar_ambos(bv, sizeof bv, bf, sizeof bf, 1, "limpieza");
    /* ---- 1b. los del corpus */
    int nprog = 0, nmut = 0;
    if (argc > 1) {
        FILE *f = fopen(argv[1], "rb");
        VER(f != 0, "se puede leer %s", argv[1]);
        static uint8_t buf[1 << 22];
        unsigned long tot = f ? fread(buf, 1, sizeof buf, f) : 0;
        if (f) fclose(f);
        for (unsigned long p = 0; p + 4 <= tot;) {
            uint32_t a, b;
            memcpy(&a, buf + p, 4); p += 4;
            if (p + a + 4 > tot) break;
            uint8_t *vs = buf + p; p += a;
            memcpy(&b, buf + p, 4); p += 4;
            if (p + b > tot) break;
            uint8_t *fs = buf + p; p += b;
            nprog++;
            validar_ambos(vs, a, fs, b, 1, "programa del corpus");
            /* mutaciones: cada una tiene que rechazarse */
            static uint8_t c[40000];
            gpu3d_r5_prog_t h;
            memcpy(&h, fs, 64);
            if (b <= sizeof c && h.n >= 2) {
                uint32_t i = azar(h.n - 1), *w;
                memcpy(c, fs, b); w = (uint32_t *)(c + 64 + 24 * i);
                if ((w[0] & 3u) != 3u) { w[0] = (w[0] & ~3u) | 2u; validar_ambos(vs, a, c, b, 0, "FS con control de flujo"); nmut++; }
                memcpy(c, fs, b); w = (uint32_t *)(c + 64 + 24 * i);
                w[0] |= 1u << 8; validar_ambos(vs, a, c, b, 0, "FS con LAST en medio"); nmut++;
                memcpy(c, fs, b); w = (uint32_t *)(c + 64 + 24 * i);
                if ((w[0] & 3u) != 3u) { w[1] = (w[1] & ~1023u) | (1u << 9); validar_ambos(vs, a, c, b, 0, "FS con origen relativo"); nmut++; }
                memcpy(c, fs, b); w = (uint32_t *)(c + 64 + 24 * i);
                if ((w[0] & 3u) != 3u) { w[5] = (w[5] & ~(127u << 4)) | (127u << 4); if (h.temps < 128) { validar_ambos(vs, a, c, b, 0, "FS con destino fuera"); nmut++; } }
                memcpy(c, fs, b); c[b - 1] = 1; validar_ambos(vs, a, c, b, 0, "FS sin el 0 final"); nmut++;
            }
            memcpy(&h, vs, 64);
            if (a <= sizeof c && h.n >= 1) {
                uint32_t i = azar(h.n), *w;
                memcpy(c, vs, a); w = (uint32_t *)(c + 64 + 16 * i);
                w[1] |= 1u << 4; validar_ambos(c, a, fs, b, 0, "VS con origen relativo"); nmut++;
                memcpy(c, vs, a); w = (uint32_t *)(c + 64 + 16 * i);
                w[0] |= 1u << 26; validar_ambos(c, a, fs, b, 0, "VS con predicado"); nmut++;
                memcpy(c, vs, a); w = (uint32_t *)(c + 64 + 16 * i);
                w[2] = (w[2] & ~3u) | 2u; w[2] = (w[2] & ~(255u << 5)) | (250u << 5);
                w[1] = (w[1] & ~3u) | 2u; w[1] = (w[1] & ~(255u << 5)) | (251u << 5);
                validar_ambos(c, a, fs, b, 0, "VS con dos constantes distintas"); nmut++;
                memcpy(c, vs, a); ((gpu3d_r5_prog_t *)c)->n = h.n + 1; validar_ambos(c, a, fs, b, 0, "VS con el tamaño mal"); nmut++;
            }
            /* el estado de un dibujo con este programa */
            gpu3d_r5_prog_t xv, xf;
            char m[64];
            if (r5v4_validar_vs(vs, a, &xv, m, sizeof m) && r5v4_validar_fs(fs, b, &xf, m, sizeof m)) {
                static uint32_t q[40000];
                g3d_fila_t fl;
                g3d_fila_iniciar(&fl, q, 40000);
                r5v4_estado_programa(&fl, &xv, (const uint32_t *)(vs + 64), &xf, (const uint32_t *)(fs + 64), 2);
                provar_fila(&fl, "estado del programa");
                /* RS: cuenta de coordenadas = 4 * ntc; colores 2; VAP_OUT_VTX_FMT_1 con 4 componentes por coordenada */
                int vi_rs = 0, vi_fmt = 0, vi_pix = 0;
                for (uint32_t k = 0; k + 1 < fl.n; k += 2) {
                    uint32_t reg = (fl.p[k] & 0x1FFFu) << 2, v = fl.p[k + 1];
                    if (reg == R5_RS_COUNT) vi_rs = (v & 127u) == 4u * xv.ntc && ((v >> 7) & 15u) == 2u;
                    if (reg == R5_VAP_OUT_VTX_FMT_1) { uint32_t e = 0; for (uint32_t t = 0; t < xv.ntc; t++) e |= 4u << (3 * t); vi_fmt = v == e; }
                    if (reg == R5_US_PIXSIZE) vi_pix = v == xf.temps - 1u && v >= 1u + xf.ntc;
                }
                VER(vi_rs && vi_fmt && vi_pix, "RS, formato de salida y PIXSIZE cuadran con la cabecera (ntc %u, temps %u)", xv.ntc, xf.temps);
            }
        }
        VER(nprog >= 30, "el corpus tiene programas (%d)", nprog);
    }
    /* ---- 2. disposición de texturas */
    r5v4_disp_t d;
    VER(r5v4_dispor(&d, 256, 256, 9, 0) && d.passo_px[0] == 256 && d.passo_px[8] == 8 && d.off[1] == 256 * 256 * 4 && !d.passo_proprio,
        "256x256 con 9 niveles: pasos y desplazamientos");
    int alin = 1;
    for (uint32_t k = 0; k < d.niveis; k++) if (d.off[k] & 31u) alin = 0;
    VER(alin, "los niveles empiezan alineados a 32 bytes");
    VER(r5v4_dispor(&d, 64, 32, 7, 0) && d.alt_al[6] == 1 && d.passo_px[6] == 8, "64x32: el último nivel 1x1 con paso de 8");
    VER(r5v4_dispor(&d, 16, 16, 5, 1) && d.faces == 6 && d.off[1] == 16 * 16 * 4 * 6, "cubo 16x16: las 6 caras de cada nivel juntas");
    VER(r5v4_dispor(&d, 320, 240, 1, 0) && d.passo_proprio && d.passo_px[0] == 320, "320x240 de un nivel: paso propio de 16");
    VER(r5v4_dispor(&d, 100, 30, 1, 0) && d.passo_px[0] == 112, "100x30: paso de 112");
    VER(!r5v4_dispor(&d, 100, 64, 3, 0), "NPOT con mipmaps: no (por la CPU)");
    VER(!r5v4_dispor(&d, 2049, 4, 1, 0) && !r5v4_dispor(&d, 4, 4, 13, 0), "fuera de los límites: no");
    /* ---- 3. el montón */
    static r5v4_monte_t m;
    r5v4_monte_iniciar(&m, 64u << 20);
    static uint32_t off[400], tam[400];
    int vivos = 0, solape = 0;
    for (int it = 0; it < 4000; it++) {
        if (vivos < 400 && (azar(3) || !vivos)) {
            uint32_t t = 1 + azar(1u << 18), o = r5v4_monte_criar(&m, t);
            if (o == 0xFFFFFFFFu) continue;
            if ((o & 4095u) || o + t > m.total) solape = 1;
            for (int i = 0; i < vivos; i++) if (o < off[i] + tam[i] && off[i] < o + t) solape = 1;
            off[vivos] = o; tam[vivos] = t; vivos++;
        } else {
            int i = (int)azar((uint32_t)vivos);
            r5v4_monte_soltar(&m, off[i]);
            off[i] = off[vivos - 1]; tam[i] = tam[vivos - 1]; vivos--;
        }
    }
    VER(!solape && m.n == (uint32_t)vivos, "montón: %d huecos sin solapes ni fugas", vivos);
    for (int i = 0; i < vivos; i++) r5v4_monte_soltar(&m, off[i]);
    VER(m.n == 0 && r5v4_monte_criar(&m, 64u << 20) == 0, "montón: vacío otra vez entero");
    /* ---- 4. el estado de fragmentos */
    {
        static uint32_t q[2000];
        g3d_fila_t fl;
        gpu3d_v4_estado_t e;
        memset(&e, 0, sizeof e);
        e.vp[2] = 320; e.vp[3] = 240; e.masc_cor = 15; e.z_on = 1; e.z_func = 1; e.z_escrita = 1; e.mez_on = 1;
        e.src_rgb = 6; e.dst_rgb = 7; e.src_a = 1; e.dst_a = 0; e.est_on = 1; e.est[0].func = 2; e.est[1].func = 5; e.cull = 2; e.frente_ccw = 1;
        g3d_fila_iniciar(&fl, q, 2000);
        VER(r5v4_estado_frag(&fl, &e, 320, 240, 1, 1) == 1, "fragmentos: Z, esténcil de dos caras y mezcla se pueden");
        provar_fila(&fl, "estado de fragmentos");
        e.off_on = 1;
        g3d_fila_iniciar(&fl, q, 2000);
        VER(r5v4_estado_frag(&fl, &e, 320, 240, 1, 1) == 0, "polygon offset: por la CPU");
        e.off_on = 0; e.src_rgb = 10;
        VER(r5v4_estado_frag(&fl, &e, 320, 240, 1, 1) == 0, "color constante de la mezcla: por la CPU");
        e.src_rgb = 6; e.tij_on = 1; e.tij[0] = 400; e.tij[2] = 10; e.tij[3] = 10;
        VER(r5v4_estado_frag(&fl, &e, 320, 240, 1, 1) == -1, "tijera fuera del destino: nada que dibujar");
        r5v4_tex_t t = { 0x1000u, 320, 240, 1, 320, 0, 1, 1, 0, 1, 0, 1 };
        VER(!r5v4_tex_valida(&t), "NPOT con repetición: por la CPU");
        t.wrap_s = 1;
        VER(r5v4_tex_valida(&t), "NPOT sujeta al borde: sí");
        g3d_fila_iniciar(&fl, q, 2000);
        r5v4_estado_unidade(&fl, 3, &t);
        provar_fila(&fl, "unidad de textura");
        g3d_fila_iniciar(&fl, q, 2000);
        r5v4_estado_fim(&fl, 2);
        provar_fila(&fl, "vuelta a v1/v2");
    }
    /* ---- 5. tiras y abanicos */
    {
        int bien = 1;
        for (uint32_t j = 0; j < 3 * r5v4_ntri(G3D4_PRIM_TIRA, 6); j++) {
            static const uint32_t esp[12] = { 0, 1, 2, 2, 1, 3, 2, 3, 4, 4, 3, 5 };
            if (r5v4_pos(G3D4_PRIM_TIRA, j) != esp[j]) bien = 0;
        }
        VER(bien && r5v4_ntri(G3D4_PRIM_TIRA, 6) == 4, "tira de 6: 4 triángulos con la paridad de GL");
        bien = 1;
        for (uint32_t j = 0; j < 3 * r5v4_ntri(G3D4_PRIM_LEQUE, 5); j++) {
            static const uint32_t esp[9] = { 0, 1, 2, 0, 2, 3, 0, 3, 4 };
            if (r5v4_pos(G3D4_PRIM_LEQUE, j) != esp[j]) bien = 0;
        }
        VER(bien, "abanico de 5: 3 triángulos desde el 0");
        VER(r5v4_ntri(G3D4_PRIM_TRIANGULOS, 7) == 2 && r5v4_ntri(G3D4_PRIM_TIRA, 2) == 0, "triángulos sueltos y tiras cortas");
    }
    /* ---- 6. double -> float */
    VER(r5v4_double_float(0, 0x3FF00000u) == 0x3F800000u && r5v4_double_float(0, 0x3FE00000u) == 0x3F000000u &&
        r5v4_double_float(0, 0) == 0 && r5v4_double_float(0, 0xBFF00000u) == 0xBF800000u, "double 1, 0.5, 0, -1 a float");
    printf("r500_v4_unidad: %d comprobaciones, %d fallos (%d programas del corpus, %d mutaciones rechazadas)%s\n", feitas, falhas, nprog, nmut,
           falhas ? "" : "; todo bien");
    return falhas ? 1 : 0;
}
