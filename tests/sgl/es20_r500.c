// SPDX-License-Identifier: GPL-3.0-only
/* es20_r500.c - prueba en el PC de la traducción RI -> R500 de SaguiGL 2.0 (D490).
 *
 *   es20_r500 [--fp24] [--opcoes N] [-v] corpus.txt ...
 *
 * El corpus son pares de sombreadores tal como los vuelca la libsgl con SGL2_FONTES=fichero (cada programa enlazado: «; VS»,
 * la fuente, «; FS», la fuente, «; FIN»). Para cada programa distinto: compila las dos etapas (sgl_glsl.c), las enlaza por
 * nombre como sgl2.c, da valores al azar a los uniformes (enteros pequeños a los int/bool, para que los bucles hasta un
 * uniforme terminen) y la traduce (sgl_r500.c). Después ejecuta el programa de vértices de la R500 en el simulador
 * (r500_sim.h) y el de la RI en el intérprete de la CPU (sgl_ri_cpu.c) con los mismos atributos al azar, y lo mismo con el de
 * fragmentos, de 2x2 en 2x2, con varyings que varían linealmente en el cuadrado (para las derivadas) y una textura de mentira
 * que es la misma función en los dos lados. Compara las salidas: posición y varyings (relativo 1e-4), color (en unidades de
 * 8 bits) y descartes. Termina con «r500: ...» y sale con 1 si algo no cuadra. */
#include "sgl_ri.h"
#include "sgl_r500.h"
#include "../../kernel/inc/abi.h"
#include "r500_sim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define GL_INT_ 0x1404
#define GL_BOOL_ 0x8B56

static uint32_t semente = 12345;
static float azar(float a, float b) { semente = semente * 1103515245u + 12345u; return a + (b - a) * (float)((semente >> 8) & 0xFFFF) / 65535.0f; }

static void textura_falsa(int unid, int cubo, int op, const float c[4], float o[4])
{
    float b = (op == 4 || op == 5) ? c[3] * 0.01f : 0.0f;
    if (cubo) {
        o[0] = 0.5f + 0.5f * sinf(c[0] * 1.3f + c[1] * 0.7f + unid * 0.3f) + b;
        o[1] = 0.5f + 0.5f * sinf(c[1] * 1.1f - c[2] * 0.9f) + b;
        o[2] = 0.5f + 0.5f * sinf(c[2] * 1.7f + c[0] * 0.2f) + b;
        o[3] = 0.75f + 0.25f * sinf(c[0] + c[1] + c[2]);
    } else {
        o[0] = 0.5f + 0.5f * sinf(c[0] * 2.1f + unid * 0.3f) + b;
        o[1] = 0.5f + 0.5f * sinf(c[1] * 1.9f + 0.4f) + b;
        o[2] = 0.5f + 0.5f * sinf((c[0] + c[1]) * 1.3f) + b;
        o[3] = 0.75f + 0.25f * sinf(c[0] * 0.7f - c[1]);
    }
}

static void amostrar_cpu(void *ctx, int amost, int alvo, int op, float coord[4][4], int vivo, int quad, float out[4][4])
{
    (void)ctx; (void)vivo; (void)quad;
    int o = op == RI_TXB ? 4 : op == RI_TXL ? 5 : 1;
    for (int v = 0; v < 4; v++) {
        float c[4] = { coord[0][v], coord[1][v], coord[2][v], coord[3][v] }, r[4];
        textura_falsa(amost, alvo == RI_TEX_CUBO, o, c, r);
        for (int k = 0; k < 4; k++) out[k][v] = r[k];
    }
}

static void valores_uni(const ri_prog_t *p, float (*u)[4])
{
    for (int r = 0; r < p->nuni; r++) for (int c = 0; c < 4; c++) u[r][c] = azar(-1.5f, 1.5f);
    for (int i = 0; i < p->nunif; i++) {
        const ri_var_t *v = &p->unif[i];
        int inteiro = (v->tipo_gl >= GL_INT_ && v->tipo_gl <= GL_INT_ + 1) || (v->tipo_gl >= 0x8B53 && v->tipo_gl <= 0x8B59);
        if (!inteiro || v->reg < 0) continue;
        int n = (v->arr ? v->arr : 1) * (v->nreg ? v->nreg : 1);
        for (int r = v->reg; r < v->reg + n && r < p->nuni; r++)
            for (int c = 0; c < 4; c++) u[r][c] = v->tipo_gl >= GL_BOOL_ ? (float)((int)azar(0, 1.99f)) : (float)((int)azar(0, 6.99f));
    }
}

typedef struct { int progs, trad, cpu, malos, erros_sim; double max_vs; long pix, pix_mal, kill_mal; int max_dif; } stats_t;
static stats_t S;
static int verboso;
static uint32_t opcoes;
static FILE *blobs;   /* --blobs fichero: los binarios traducidos (para tests/r500_v4_unidad.c, el comprobador del kernel) */

static const uint32_t *palavras(const uint8_t *b, int nb, gpu3d_r5_prog_t *h)
{
    if (nb < (int)sizeof *h) return NULL;
    memcpy(h, b, sizeof *h);
    return (const uint32_t *)(b + sizeof *h);
}

static int u8(float x) { if (!(x > 0)) return 0; if (x >= 1) return 255; return (int)(x * 255.0f + 0.5f); }

static void provar(const char *vs, const char *fs, int num)
{
    char erro[512];
    ri_prog_t *pv = sgl_glsl_compilar(vs, (int)strlen(vs), 0, erro, sizeof erro);
    ri_prog_t *pf = pv ? sgl_glsl_compilar(fs, (int)strlen(fs), 1, erro, sizeof erro) : NULL;
    if (!pv || !pf) { if (verboso) printf("  #%d no compila: %.80s\n", num, erro); if (pv) ri_liberar(pv); return; }
    S.progs++;
    /* el enlace de las varyings, como sgl2.c (ligar) */
    int mapa[RI_MAX_ENT], vent[RI_MAX_ENT], nv = 0;
    for (int i = 0; i < RI_MAX_ENT; i++) mapa[i] = -1;
    for (int i = 0; i < pf->nvary; i++) {
        ri_var_t *f = &pf->vary[i], *v = NULL;
        for (int k = 0; k < pv->nvary; k++) if (!strcmp(pv->vary[k].nome, f->nome)) v = &pv->vary[k];
        if (!v) continue;
        int k = (f->arr ? f->arr : 1) * f->nreg;
        for (int r = 0; r < k; r++) mapa[f->reg + r] = v->reg + r;
    }
    int ent_pos = -1;
    for (int r = 0; r < pf->nent; r++) {
        if (pf->ent[r].sem == RI_SEM_GENERICO && mapa[r] >= 0) vent[nv++] = r;
        if (pf->ent[r].sem == RI_SEM_POSICAO) ent_pos = r;
    }
    int sai_pos = -1;
    for (int r = 0; r < pv->nsai; r++) if (pv->sai[r].sem == RI_SEM_POSICAO) sai_pos = r;
    static float uv[256][4], uf[256][4];
    valores_uni(pv, uv); valores_uni(pf, uf);
    sgl_r5_entrada_t e = { pv, pf, mapa, vent, nv, (const float (*)[4])uv, (const float (*)[4])uf, opcoes };
    sgl_r5_prog_t o;
    if (!sgl_r5_traduzir(&e, &o)) {
        S.cpu++;
        printf("  #%d por la CPU: %s\n", num, o.motivo);
        ri_liberar(pv); ri_liberar(pf);
        return;
    }
    S.trad++;
    if (blobs) {
        uint32_t a = (uint32_t)o.nvs, b = (uint32_t)o.nfs;
        fwrite(&a, 4, 1, blobs); fwrite(o.vs, 1, a, blobs); fwrite(&b, 4, 1, blobs); fwrite(o.fs, 1, b, blobs);
    }
    gpu3d_r5_prog_t hv, hf;
    const uint32_t *wv = palavras(o.vs, o.nvs, &hv), *wf = palavras(o.fs, o.nfs, &hf);
    float vp[8] = { 160.0f, 120.0f, 0.5f, 0, 163.0f, 121.0f, 0.5f, 0 };
    /* ---- vértices */
    ri_exec_t *xv = ri_exec_criar(pv), *xf = ri_exec_criar(pf);
    ri_exec_uniformes(xv, (const float (*)[4])uv);
    ri_exec_uniformes(xf, (const float (*)[4])uf);
    double max_vs = 0;
    int mal = 0;
    static float kv[256][4], kf[256][4];
    sgl_r5_constantes(&o, 0, (const float (*)[4])uv, pv->nuni, vp, kv);
    sgl_r5_constantes(&o, 1, (const float (*)[4])uf, pf->nuni, vp, kf);
    for (int it = 0; it < 16 && !mal; it++) {
        float (*ent)[4][4] = ri_exec_ent(xv);
        static r5sim_vs_t m[4];
        for (int v = 0; v < 4; v++) {
            memset(&m[v], 0, sizeof m[v]);
            memcpy(m[v].k, kv, sizeof kv);
        }
        for (int r = 0; r < pv->nent; r++)
            for (int c = 0; c < 4; c++) for (int v = 0; v < 4; v++) { float x = azar(-2, 2); ent[r][c][v] = x; m[v].e[r][c] = x; }
        float (*sai)[4][4] = ri_exec_sai(xv);
        memset(sai, 0, (size_t)pv->nsai * sizeof *sai);
        ri_exec_rodar(xv, 15, NULL, NULL);
        for (int v = 0; v < 4 && !mal; v++) {
            if (!r5sim_vs(&m[v], wv, (int)hv.n)) { printf("  #%d simulador de vertices: %s\n", num, m[v].erro); S.erros_sim++; mal = 1; break; }
            for (int k = -1; k < o.ntc; k++) {
                int sreg = k < 0 ? sai_pos : (k < nv ? mapa[vent[k]] : sai_pos);
                int hreg = k < 0 ? 0 : 3 + k;
                if (sreg < 0) continue;
                for (int c = 0; c < 4; c++) {
                    float a = sai[sreg][c][v], b = m[v].s[hreg][c];
                    double d = fabs((double)a - b) / (1.0 + fabs(a));
                    if (!(d <= 1e-4) && !(a != a && b != b)) {
                        if (!mal && verboso) printf("  #%d vertices: salida %d.%d CPU %g R500 %g\n", num, hreg, c, a, b);
                        mal = 1;
                    }
                    if (d > max_vs && d == d) max_vs = d;
                }
            }
        }
    }
    if (max_vs > S.max_vs) S.max_vs = max_vs;
    /* ---- fragmentos */
    long pix = 0, pmal = 0, kmal = 0;
    int max_dif = 0;
    for (int it = 0; it < 64 && !mal; it++) {
        float (*ent)[4][4] = ri_exec_ent(xf);
        static r5sim_fs_t m;
        memset(&m, 0, sizeof m);
        memcpy(m.k, kf, sizeof kf);
        for (int k = 0; k < nv; k++) {
            for (int c = 0; c < 4; c++) {
                float b0 = azar(-1.5f, 1.5f), dx = azar(-0.05f, 0.05f), dy = azar(-0.05f, 0.05f);
                for (int v = 0; v < 4; v++) { float x = b0 + dx * (v & 1) + dy * (v >> 1); ent[vent[k]][c][v] = x; m.t[2 + k][c][v] = x; }
            }
        }
        if (ent_pos >= 0) {
            for (int v = 0; v < 4; v++) {
                float w = azar(0.5f, 2.0f), x = azar(-w, w), y = azar(-w, w), z = azar(-w, w);
                float clip[4] = { x, y, z, w };
                for (int c = 0; c < 4; c++) if (o.fragcoord) m.t[2 + nv][c][v] = clip[c];
                ent[ent_pos][0][v] = x / w * vp[0] + vp[4];
                ent[ent_pos][1][v] = y / w * vp[1] + vp[5];
                ent[ent_pos][2][v] = z / w * vp[2] + vp[6];
                ent[ent_pos][3][v] = 1.0f / w;
            }
        }
        float (*sai)[4][4] = ri_exec_sai(xf);
        memset(sai, 0, (size_t)pf->nsai * sizeof *sai);
        int vivo = ri_exec_rodar(xf, 15, amostrar_cpu, NULL);
        if (!r5sim_fs(&m, wf, (int)hf.n, textura_falsa, hf.cubo)) { printf("  #%d simulador de fragmentos: %s\n", num, m.erro); S.erros_sim++; mal = 1; break; }
        int scor = -1;
        for (int r = 0; r < pf->nsai; r++) if (pf->sai[r].sem == RI_SEM_COR) scor = r;
        for (int v = 0; v < 4; v++) {
            int vc = (vivo >> v) & 1, vg = !((m.morto >> v) & 1);
            pix++;
            if (vc != vg) { kmal++; pmal++; continue; }
            if (!vc || scor < 0) continue;
            int d = 0;
            for (int c = 0; c < 4; c++) { int x = abs(u8(sai[scor][c][v]) - u8(m.cor[c][v])); if (x > d) d = x; }
            if (d > max_dif) max_dif = d;
            if (d > 2) {
                if (verboso && pmal < 2) printf("  #%d fragmentos: via %d CPU %g %g %g %g R500 %g %g %g %g\n", num, v, sai[scor][0][v], sai[scor][1][v], sai[scor][2][v], sai[scor][3][v], m.cor[0][v], m.cor[1][v], m.cor[2][v], m.cor[3][v]);
                pmal++;
            }
        }
    }
    S.pix += pix; S.pix_mal += pmal; S.kill_mal += kmal;
    if (max_dif > S.max_dif) S.max_dif = max_dif;
    int ruim = mal || pmal * 100 > pix;   /* más de un 1 % de los píxeles de un programa con más de 2/255 */
    if (ruim) S.malos++;
    if (verboso || ruim)
        printf("  #%d %s: VS %d inst %d temp, FS %d inst %d temp %d tex, %d varyings%s, %d variantes; VS err %.2g; FS %ld/%ld pixeles distintos (max %d, descartes %ld)\n",
               num, ruim ? "MAL" : "bien", o.vs_inst, o.vs_temps, o.fs_inst, o.fs_temps, o.fs_tex, nv, o.fragcoord ? "+FragCoord" : "", o.ndep ? 2 : 1,
               max_vs, pmal, pix, max_dif, kmal);
    ri_exec_liberar(xv); ri_exec_liberar(xf);
    sgl_r5_liberar(&o);
    ri_liberar(pv); ri_liberar(pf);
}

/* el corpus: «; VS\n...; FS\n...; FIN\n» */
static char *ler_tudo(const char *fn)
{
    FILE *f = fopen(fn, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b) b[n] = 0;
    return b;
}

int main(int argc, char **argv)
{
    static char *vistos[4096];
    int nvistos = 0, num = 0;
    for (int a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--fp24")) { r5sim_fp24 = 1; continue; }
        if (!strcmp(argv[a], "-v")) { verboso = 1; continue; }
        if (!strcmp(argv[a], "--opcoes") && a + 1 < argc) { opcoes = (uint32_t)strtoul(argv[++a], NULL, 0); continue; }
        if (!strcmp(argv[a], "--blobs") && a + 1 < argc) { blobs = fopen(argv[++a], "wb"); continue; }
        char *t = ler_tudo(argv[a]);
        if (!t) { fprintf(stderr, "no se puede leer %s\n", argv[a]); return 2; }
        for (char *p = strstr(t, "; VS\n"); p; p = strstr(p, "; VS\n")) {
            char *vs = p + 5, *fs = strstr(vs, "; FS\n");
            if (!fs) break;
            *fs = 0; fs += 5;
            char *fim = strstr(fs, "; FIN\n");
            if (!fim) break;
            *fim = 0;
            p = fim + 6;
            /* cada par una vez */
            size_t lv = strlen(vs), lf = strlen(fs);
            char *chave = malloc(lv + lf + 2);
            memcpy(chave, vs, lv); chave[lv] = 1; memcpy(chave + lv + 1, fs, lf + 1);
            int ja = 0;
            for (int i = 0; i < nvistos && !ja; i++) if (!strcmp(vistos[i], chave)) ja = 1;
            if (ja || nvistos >= 4096) { free(chave); continue; }
            vistos[nvistos++] = chave;
            provar(vs, fs, ++num);
        }
    }
    if (blobs) fclose(blobs);
    printf("r500: %d programas, %d traducidos, %d por la CPU, %d mal, %d errores del simulador; VS error relativo max %.2g; "
           "FS %ld de %ld pixeles distintos (max %d/255), %ld descartes distintos%s\n",
           S.progs, S.trad, S.cpu, S.malos, S.erros_sim, S.max_vs, S.pix_mal, S.pix, S.max_dif, S.kill_mal, r5sim_fp24 ? " (fp24)" : "");
    return S.malos || S.erros_sim ? 1 : 0;
}
