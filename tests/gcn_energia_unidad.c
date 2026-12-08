// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_energia_unidad.c - prueba en el PC de la energía de las APU GCN (D637, h633): el «clock gating» del GFX
 * (gcn_pm4.c, gcn_cg_*) con un RLC simulado, UVD/VCE y la temperatura por un SMU simulado (gcn_smu8.c) y la tabla
 * de niveles de la SCLK de una BIOS ATOM de juguete (smu8_tabela_sclk).
 *   gcc -O2 -Wall -Wextra -DR600_ANFITRION -I kernel/inc tests/gcn_energia_unidad.c kernel/dispositivos/gcn_pm4.c \
 *       kernel/dispositivos/gcn_smu8.c ... */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gcn_pm4.h"
#include "gcn_smu8.h"

static int falhas;
#define VER(c, ...) do { if (!(c)) { falhas++; printf("FALLO (linea %d): ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ------------------------------------------------------------ el RLC simulado */
typedef struct {
    uint32_t r[0x10000];          /* registros por su número en palabras (hasta 0xFFFF) */
    bool rlc_contesta;            /* el microcódigo del RLC baja CMD de RLC_SAFE_MODE */
    int  deixa_de_contestar_em;   /* tras tantas peticiones de modo seguro, deja de contestar (-1: nunca) */
    bool serdes_preso;            /* el serdes no queda libre nunca */
    bool cgcg_nao_fica;           /* RLC_CGCG_CGLS_CTRL no guarda los bits 0 y 1 */
    int  seguro;                  /* 1 dentro del modo seguro */
    int  pedidos, escritas_fora;  /* peticiones de modo seguro; escrituras de relojes fuera del modo seguro */
    uint32_t bpm[4];              /* último valor mandado a cada registro del BPM (0xFF = ninguno) */
    int  pausas;
} rlc_t;

static bool e_relogio(uint32_t reg)
{
    return reg == GCN_mmRLC_CGTT_MGCG_OVERRIDE || reg == GCN_mmRLC_CGCG_CGLS_CTRL || reg == GCN_mmCGTS_SM_CTRL_REG ||
           reg == GCN_mmRLC_MEM_SLP_CNTL || reg == GCN_mmCP_MEM_SLP_CNTL || reg == GCN_mmRLC_SERDES_WR_CTRL;
}

static uint32_t rlc_rd(void *c, uint32_t reg)
{
    rlc_t *s = c;
    if (reg == GCN_mmRLC_SERDES_CU_BUSY || reg == GCN_mmRLC_SERDES_NONCU_BUSY) return s->serdes_preso ? 1u : 0u;
    return s->r[reg & 0xFFFFu];
}

static void rlc_wr(void *c, uint32_t reg, uint32_t v)
{
    rlc_t *s = c;
    if (reg == GCN_mmRLC_SAFE_MODE) {
        if (v & GCN_RLC_SEGURO_CMD) {
            s->pedidos++;
            bool contesta = s->rlc_contesta && (s->deixa_de_contestar_em < 0 || s->pedidos <= s->deixa_de_contestar_em);
            if (contesta) { s->seguro = (v >> 1) & 1u; v &= ~GCN_RLC_SEGURO_CMD; }
        }
        s->r[reg] = v;
        return;
    }
    if (e_relogio(reg) && !s->seguro) s->escritas_fora++;
    if (reg == GCN_mmRLC_SERDES_WR_CTRL) s->bpm[(v >> 28) & 3u] = (v >> 16) & 0x3FFu;
    if (reg == GCN_mmRLC_CGCG_CGLS_CTRL && s->cgcg_nao_fica) v &= ~3u;
    s->r[reg & 0xFFFFu] = v;
}

static void rlc_pausa(void *c, uint32_t us) { rlc_t *s = c; (void)us; s->pausas++; }

static rlc_t R;
static void rlc_novo(gcn_cp_io_t *io)
{
    memset(&R, 0, sizeof R);
    R.rlc_contesta = true;
    R.deixa_de_contestar_em = -1;
    for (int i = 0; i < 4; i++) R.bpm[i] = 0xFF;
    /* Como deja el arranque del anillo el 745 G3 (D625/D629): MGCG forzado, CGCG y CGLS fuera, RLC en marcha. */
    R.r[GCN_mmRLC_CNTL] = GCN_RLC_F32;
    R.r[GCN_mmRLC_CGTT_MGCG_OVERRIDE] = 0xFFFFFFFFu;
    R.r[GCN_mmRLC_CGCG_CGLS_CTRL] = 0x3Cu;
    R.r[GCN_mmCGTS_SM_CTRL_REG] = GCN_CGTS_OURO_CZ;
    R.r[GCN_mmRLC_GPM_STAT] = 0x16u;
    R.r[GCN_mmGRBM_GFX_INDEX] = 0xE0000000u;
    R.r[GCN_mmCP_INT_CNTL_RING0] = 0;
    io->ctx = &R; io->rd = rlc_rd; io->wr = rlc_wr; io->pausa_us = rlc_pausa;
}

static void provar_cg(void)
{
    gcn_cp_io_t io;
    gcn_cg_t e;
    char m[128];
    const uint32_t todo = GCN_CG_MGCG | GCN_CG_CGCG | GCN_CG_CGLS | GCN_CG_CGTS | GCN_CG_CGTS_LS | GCN_CG_RLC_LS | GCN_CG_CP_LS;

    /* 1. Sale: todo encendido, con los valores de Linux, y todo dentro del modo seguro. */
    rlc_novo(&io);
    memset(&e, 0, sizeof e);
    VER(gcn_cg_ler(&io) == 0, "al empezar no hay nada encendido (%x)", gcn_cg_ler(&io));
    VER(gcn_cg_ligar(&io, &e, true, m, sizeof m), "el «clock gating» se enciende: %s", m);
    VER(e.ligado && e.com_int && (e.estado & todo) == todo, "estado %x", e.estado);
    VER(R.r[GCN_mmRLC_CGCG_CGLS_CTRL] == 0x0020003Fu, "CGCG_CGLS_CTRL %x (cz_mgcg_cgcg_init con CGCG y CGLS)", R.r[GCN_mmRLC_CGCG_CGLS_CTRL]);
    VER(R.r[GCN_mmCGTS_SM_CTRL_REG] == 0x96940200u, "CGTS_SM_CTRL_REG %x", R.r[GCN_mmCGTS_SM_CTRL_REG]);
    VER(R.r[GCN_mmRLC_CGTT_MGCG_OVERRIDE] == 0xFFFFFFE0u, "MGCG_OVERRIDE %x (en una APU, GRBM se queda forzado)", R.r[GCN_mmRLC_CGTT_MGCG_OVERRIDE]);
    VER((R.r[GCN_mmRLC_MEM_SLP_CNTL] & 1u) && (R.r[GCN_mmCP_MEM_SLP_CNTL] & 1u), "MGLS del RLC y del CP");
    VER(R.r[GCN_mmCP_INT_CNTL_RING0] == GCN_CP_INT_REPOSO, "avisos de reposo del CP %x", R.r[GCN_mmCP_INT_CNTL_RING0]);
    VER(R.bpm[3] == 0 && R.bpm[2] == 0 && R.bpm[0] == 1, "BPM: MGCG y CGCG sin forzar y CGLS puesto (%x %x %x)", R.bpm[3], R.bpm[2], R.bpm[0]);
    VER(R.escritas_fora == 0, "%d escrituras de relojes fuera del modo seguro", R.escritas_fora);
    VER(R.seguro == 0 && R.r[GCN_mmRLC_SAFE_MODE] == 0 && R.pedidos == 4, "dos entradas y dos salidas del modo seguro (%d)", R.pedidos);
    VER(R.r[GCN_mmGRBM_GFX_INDEX] == 0xE0000000u, "GRBM_GFX_INDEX en difusion al terminar");
    VER(e.esgotadas == 0 && e.esperas >= 5, "esperas del serdes %u, agotadas %u", e.esperas, e.esgotadas);
    /* Encender otra vez no hace nada. */
    int p0 = R.pedidos;
    VER(gcn_cg_ligar(&io, &e, true, m, sizeof m) && R.pedidos == p0, "encender dos veces no repite nada");
    /* Y se apaga: todo como al empezar. */
    VER(gcn_cg_desligar(&io, &e, m, sizeof m), "se apaga: %s", m);
    VER(!e.ligado && gcn_cg_ler(&io) == 0, "apagado (%x)", gcn_cg_ler(&io));
    VER(R.r[GCN_mmRLC_CGTT_MGCG_OVERRIDE] == 0xFFFFFFFFu && R.r[GCN_mmRLC_CGCG_CGLS_CTRL] == 0x3Cu &&
        R.r[GCN_mmCGTS_SM_CTRL_REG] == GCN_CGTS_OURO_CZ && R.r[GCN_mmRLC_MEM_SLP_CNTL] == 0 && R.r[GCN_mmCP_MEM_SLP_CNTL] == 0 &&
        R.r[GCN_mmCP_INT_CNTL_RING0] == 0, "los registros, como antes de encender");
    VER(R.bpm[3] == 1 && R.bpm[2] == 1 && R.bpm[0] == 0, "BPM: MGCG y CGCG forzados y CGLS quitado");
    VER(gcn_cg_desligar(&io, &e, m, sizeof m), "apagar dos veces no hace nada");

    /* 2. Sin los avisos de reposo (el IH encendido): CP_INT_CNTL_RING0 no se toca. */
    rlc_novo(&io);
    memset(&e, 0, sizeof e);
    VER(gcn_cg_ligar(&io, &e, false, m, sizeof m) && !e.com_int && R.r[GCN_mmCP_INT_CNTL_RING0] == 0, "sin avisos de reposo");

    /* 3. El RLC no contesta al modo seguro: nada escrito. */
    rlc_novo(&io);
    R.rlc_contesta = false;
    memset(&e, 0, sizeof e);
    VER(!gcn_cg_ligar(&io, &e, true, m, sizeof m) && !e.ligado, "sin RLC no se enciende");
    VER(R.r[GCN_mmRLC_CGTT_MGCG_OVERRIDE] == 0xFFFFFFFFu && R.r[GCN_mmRLC_CGCG_CGLS_CTRL] == 0x3Cu && R.r[GCN_mmRLC_SAFE_MODE] == 0 &&
        R.escritas_fora == 0, "y no se escribe ningun registro de relojes (%s)", m);
    VER(R.pausas <= (int)GCN_CG_VOLTAS * 2 + 4, "la espera tiene tope (%d pausas)", R.pausas);

    /* 4. El RLC parado: ni se intenta. */
    rlc_novo(&io);
    R.r[GCN_mmRLC_CNTL] = 0;
    memset(&e, 0, sizeof e);
    VER(!gcn_cg_ligar(&io, &e, true, m, sizeof m) && R.pedidos == 0, "con el RLC parado no se pide el modo seguro");

    /* 5. El RLC deja de contestar a medias: se deshace y los registros vuelven. */
    rlc_novo(&io);
    R.deixa_de_contestar_em = 2;   /* entra y sale para el MGCG; no entra para el CGCG */
    memset(&e, 0, sizeof e);
    VER(!gcn_cg_ligar(&io, &e, true, m, sizeof m) && !e.ligado, "a medias: falla");
    VER(R.r[GCN_mmRLC_CGTT_MGCG_OVERRIDE] == 0xFFFFFFFFu && R.r[GCN_mmRLC_CGCG_CGLS_CTRL] == 0x3Cu &&
        R.r[GCN_mmCGTS_SM_CTRL_REG] == GCN_CGTS_OURO_CZ && R.r[GCN_mmRLC_MEM_SLP_CNTL] == 0 && R.r[GCN_mmCP_MEM_SLP_CNTL] == 0,
        "a medias: los registros vuelven a como estaban (%s)", m);

    /* 6. Un registro que no se queda: se detecta al leer de vuelta y se deshace. */
    rlc_novo(&io);
    R.cgcg_nao_fica = true;
    memset(&e, 0, sizeof e);
    VER(!gcn_cg_ligar(&io, &e, true, m, sizeof m) && !e.ligado && R.r[GCN_mmRLC_CGTT_MGCG_OVERRIDE] == 0xFFFFFFFFu,
        "lo que no se lee de vuelta no se da por encendido (%s)", m);

    /* 7. El serdes siempre ocupado: termina (con tope) y lo cuenta. */
    rlc_novo(&io);
    R.serdes_preso = true;
    memset(&e, 0, sizeof e);
    (void)gcn_cg_ligar(&io, &e, true, m, sizeof m);
    VER(e.esgotadas > 0 && R.pausas < 40 * (int)GCN_CG_VOLTAS, "serdes ocupado: %u esperas agotadas, %d pausas", e.esgotadas, R.pausas);
}

/* ------------------------------------------------------------ el SMU simulado */
typedef struct {
    uint32_t idx, msg, resp, arg;
    uint32_t funcoes, rev, temp;
    bool uvd, vce;                /* encendidos */
    bool rechaza_vce, mudo;
    int  prazo;
    uint32_t msgs[64];
    int  n;
} smu_t;
static smu_t S;

static uint32_t s_rd(void *c, uint32_t r)
{
    (void)c;
    if (r == SMU8_IND_INDEX) return S.idx;
    if (r == SMU8_IND_DATA)
        return S.idx == SMU8_IX_REV ? S.rev : S.idx == SMU8_IX_TEMP ? S.temp : S.idx == SMU8_IX_PERFIL2 ? (S.uvd || S.vce ? 0x7777u : 0u) : 0u;
    if (r == SMU8_RESP) return S.resp;
    if (r == SMU8_ARG) return S.arg;
    if (r == SMU8_MSG) return S.msg;
    return 0;
}

static void s_wr(void *c, uint32_t r, uint32_t v)
{
    (void)c;
    if (r == SMU8_IND_INDEX) S.idx = v;
    else if (r == SMU8_ARG) S.arg = v;
    else if (r == SMU8_RESP) S.resp = v;
    else if (r == SMU8_MSG) {
        S.msg = v;
        if (S.n < 64) S.msgs[S.n++] = v;
        if (S.mudo) return;
        S.resp = SMU8_OK;
        switch (v) {
        case SMU8_MSG_ESTADO: S.arg = S.funcoes; break;
        case SMU8_MSG_DESABILITAR: S.funcoes &= ~S.arg; break;
        case SMU8_MSG_HABILITAR: S.funcoes |= S.arg; break;
        case SMU8_MSG_UVD_OFF: S.uvd = false; break;
        case SMU8_MSG_UVD_ON: S.uvd = true; break;
        case SMU8_MSG_VCE_OFF: if (S.rechaza_vce) S.resp = 0xFF; else S.vce = false; break;
        case SMU8_MSG_VCE_ON: S.vce = true; break;
        default: S.resp = 0xFE; break;
        }
    }
}
static void s_prazo(void *c, uint32_t ms) { (void)c; S.prazo = (int)ms * 10; }
static bool s_esgotado(void *c) { (void)c; return --S.prazo <= 0; }
static const smu8_io_t s_io = { NULL, s_rd, s_wr, s_prazo, s_esgotado, NULL, NULL };

static void smu_novo(void)
{
    memset(&S, 0, sizeof S);
    S.resp = SMU8_OK;
    S.funcoes = 0x5CAC08E4u | SMU8_UVD_DPM;
    S.rev = 1u << 9;
    S.uvd = S.vce = true;
}

static void provar_smu(void)
{
    smu8_estado_t e;
    smu8_mm_t mm;
    char m[128];

    /* 1. Se apagan y vuelven; el DPM de UVD (que cambió el marcador) vuelve a encenderse. */
    smu_novo();
    memset(&e, 0, sizeof e);
    memset(&mm, 0, sizeof mm);
    VER(smu8_multimedia_desligar(&s_io, &e, &mm, m, sizeof m), "UVD y VCE se apagan: %s", m);
    VER(!S.uvd && !S.vce && mm.uvd_off && mm.vce_off && mm.rev == 1 && !mm.ja_desligados && mm.perfil2 == 0x7777u, "apagados");
    VER(mm.dpm_desligado == SMU8_UVD_DPM, "solo el DPM de UVD cambio el marcador (%x)", mm.dpm_desligado);
    VER(!e.tocado, "no cuenta como SCLK tocada");
    int n0 = S.n;
    VER(smu8_multimedia_desligar(&s_io, &e, &mm, m, sizeof m) && S.n == n0, "apagar dos veces no manda nada");
    VER(smu8_multimedia_ligar(&s_io, &e, &mm, m, sizeof m), "vuelven: %s", m);
    VER(S.uvd && S.vce && !mm.uvd_off && !mm.vce_off && !mm.dpm_desligado && (S.funcoes & SMU8_UVD_DPM), "encendidos y el DPM de UVD otra vez");
    n0 = S.n;
    VER(smu8_multimedia_ligar(&s_io, &e, &mm, m, sizeof m) && S.n == n0, "encender sin haber apagado no manda nada");

    /* 1b. Como el 745 G3: la BIOS ya los dejó apagados (PROFILE_INDEX_2 0): ni un mensaje, ni al apagar ni al soltar. */
    smu_novo();
    S.uvd = S.vce = false;
    memset(&e, 0, sizeof e);
    memset(&mm, 0, sizeof mm);
    VER(smu8_multimedia_desligar(&s_io, &e, &mm, m, sizeof m) && mm.ja_desligados && !mm.uvd_off && !mm.vce_off && S.n == 0,
        "ya apagados: no se manda nada (%d mensajes)", S.n);
    VER(smu8_multimedia_ligar(&s_io, &e, &mm, m, sizeof m) && S.n == 0 && !S.uvd && !S.vce, "y al soltar no se encienden");

    /* 2. Revisión 0: no se manda ningún mensaje. */
    smu_novo();
    S.rev = 0;
    memset(&e, 0, sizeof e);
    memset(&mm, 0, sizeof mm);
    VER(!smu8_multimedia_desligar(&s_io, &e, &mm, m, sizeof m) && S.n == 0 && S.uvd && S.vce, "revision 0: nada (%s)", m);

    /* 3. El SMU rechaza VCE: UVD queda apagado y anotado, y vuelve. */
    smu_novo();
    S.rechaza_vce = true;
    memset(&e, 0, sizeof e);
    memset(&mm, 0, sizeof mm);
    VER(!smu8_multimedia_desligar(&s_io, &e, &mm, m, sizeof m) && mm.uvd_off && !mm.vce_off && !S.uvd && S.vce, "VCE rechazado (%s)", m);
    VER(smu8_multimedia_ligar(&s_io, &e, &mm, m, sizeof m) && S.uvd, "y UVD vuelve");

    /* 4. El SMU deja de contestar: un mensaje y ninguno más. */
    smu_novo();
    S.mudo = true;
    memset(&e, 0, sizeof e);
    memset(&mm, 0, sizeof mm);
    VER(!smu8_multimedia_desligar(&s_io, &e, &mm, m, sizeof m) && e.mudo && S.n == 1, "mudo: un mensaje y ninguno mas (%d)", S.n);
    VER(!smu8_multimedia_desligar(&s_io, &e, &mm, m, sizeof m) && S.n == 1, "y despues ni se intenta");

    /* 5. Los mensajes nuevos están en la lista cerrada y los demás no. */
    smu_novo();
    memset(&e, 0, sizeof e);
    VER(smu8_mensagem(&s_io, &e, 0x00Bu /* ACPPowerOFF */, 0, NULL) == -1 && S.n == 0, "ACPPowerOFF no esta en la lista");
    VER(smu8_mensagem(&s_io, &e, 0x00Du /* SDMAPowerOFF */, 0, NULL) == -1 && S.n == 0, "SDMAPowerOFF tampoco");

    /* 6. La temperatura (smu8_thermal_get_temperature): 1/8 de grado en 31:21, y el margen de -49. */
    smu_novo();
    S.temp = (51u * 8u + 4u) << 21;
    VER(smu8_temperatura_mc(&s_io) == 51500, "51,5 C (%d)", smu8_temperatura_mc(&s_io));
    S.temp = (100u * 8u) << 21 | 1u << 19;
    VER(smu8_temperatura_mc(&s_io) == 51000, "con el margen de -49 (%d)", smu8_temperatura_mc(&s_io));
}

/* ------------------------------------------------------------ la tabla de la SCLK */
static void p16(uint8_t *b, uint32_t o, uint32_t v) { b[o] = (uint8_t)v; b[o + 1] = (uint8_t)(v >> 8); }

/* Una BIOS ATOM de juguete con los ocho niveles del 745 G3 (leídos de su tabla VFCT el 2026-12-08). */
static uint32_t rom_montar(uint8_t *b, uint32_t tam, uint32_t n)
{
    static const uint32_t c10[8] = { 20000, 28800, 35122, 45000, 55385, 65455, 68572, 72000 };
    static const uint8_t vid[8] = { 108, 102, 98, 86, 74, 64, 58, 56 };
    memset(b, 0, tam);
    p16(b, 0, 0xAA55);
    p16(b, 0x48, 0x100);                       /* la cabecera ATOM */
    memcpy(b + 0x104, "ATOM", 4);
    p16(b, 0x100 + 0x20, 0x200);               /* la tabla maestra de datos */
    p16(b, 0x200, 4 + 34 * 2);
    p16(b, 0x200 + 4 + 15 * 2, 0x300);         /* PowerPlayInfo */
    p16(b, 0x300, 200);                        /* tamaño */
    p16(b, 0x300 + 19, 88);                    /* usTableSize */
    p16(b, 0x300 + 54, 100);                   /* usVddcDependencyOnSCLKOffset */
    b[0x300 + 100] = (uint8_t)n;
    for (uint32_t i = 0; i < n && i < 8; i++) {
        uint32_t e = 0x300 + 101 + 5 * i;
        p16(b, e, c10[i] & 0xFFFF);
        b[e + 2] = (uint8_t)(c10[i] >> 16);
        p16(b, e + 3, vid[i]);
    }
    return tam;
}

static void provar_tabela(void)
{
    static uint8_t rom[0x800];
    uint32_t khz[SMU8_NIVEIS];
    uint8_t vid[SMU8_NIVEIS];
    uint32_t t = rom_montar(rom, sizeof rom, 8);
    VER(smu8_tabela_sclk(rom, t, khz, vid) == 8, "ocho niveles");
    VER(khz[0] == 200000 && khz[5] == 654550 && khz[7] == 720000 && vid[0] == 108 && vid[7] == 56, "200 MHz ... 720 MHz (%u %u %u)", khz[0], khz[5], khz[7]);
    VER(SMU8_MV_VID((uint32_t)vid[0] << 24) == 875, "el VID del nivel 0 son 875 mV");
    /* Imágenes que no valen: ninguna lee fuera ni devuelve niveles. */
    VER(smu8_tabela_sclk(rom, 0x100, khz, vid) == 0, "imagen corta");
    VER(smu8_tabela_sclk(NULL, t, khz, vid) == 0, "sin imagen");
    rom[0] = 0;
    VER(smu8_tabela_sclk(rom, t, khz, vid) == 0, "sin 55 AA");
    rom_montar(rom, sizeof rom, 8); rom[0x104] = 'X';
    VER(smu8_tabela_sclk(rom, t, khz, vid) == 0, "sin ATOM");
    rom_montar(rom, sizeof rom, 9);
    VER(smu8_tabela_sclk(rom, t, khz, vid) == 0, "nueve niveles: no");
    rom_montar(rom, sizeof rom, 8); p16(rom, 0x300 + 54, 198);
    VER(smu8_tabela_sclk(rom, t, khz, vid) == 0, "la tabla se sale de PowerPlayInfo");
    rom_montar(rom, sizeof rom, 8); p16(rom, 0x300 + 101 + 5, 100);
    VER(smu8_tabela_sclk(rom, t, khz, vid) == 0, "relojes que no crecen: no");
    rom_montar(rom, sizeof rom, 8); p16(rom, 0x200 + 4 + 15 * 2, 0x7F0);
    VER(smu8_tabela_sclk(rom, t, khz, vid) == 0, "PowerPlayInfo fuera de la imagen");
    rom_montar(rom, sizeof rom, 8);
    VER(smu8_tabela_sclk(rom, 0x300 + 120, khz, vid) == 0, "imagen cortada a media tabla");
}

int main(void)
{
    provar_cg();
    provar_smu();
    provar_tabela();
    if (falhas) { printf("%d fallos\n", falhas); return 1; }
    printf("energia GCN: clock gating, UVD/VCE, temperatura y tabla de la SCLK: todo bien\n");
    return 0;
}
