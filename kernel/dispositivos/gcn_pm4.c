// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_pm4.c - paquetes PM4 de gfx8 y carga directa del microcódigo del CP y del RLC (D618, r3c). Lógica pura
 * (ver gcn_pm4.h); código propio con los números de amdgpu (MIT/X11; docs/terceros.md). */
#include "gcn_pm4.h"

/* Campos (vid.h). */
#define WD_DST_MEM_ASYNC   (5u << 8)     /* WRITE_DATA_DST_SEL(5) */
#define WD_CONFIRMAR       (1u << 20)    /* WR_CONFIRM */
#define WD_DST_REG         (0u << 8)     /* WRITE_DATA_DST_SEL(0): registro */
#define WD_MOTOR_PFP       (1u << 30)    /* WRITE_DATA_ENGINE_SEL(1) */
#define EOP_TCL1           (1u << 16)    /* EOP_TCL1_ACTION_EN */
#define EOP_TC             (1u << 17)    /* EOP_TC_ACTION_EN (L2) */
#define EOP_TC_WB          (1u << 15)    /* EOP_TC_WB_ACTION_EN */
#define EOP_DADOS_32       (1u << 29)    /* DATA_SEL(1): los 32 bits bajos */
#define PREAMBULO_INICIO   (2u << 28)    /* PACKET3_PREAMBLE_BEGIN_CLEAR_STATE */
#define PREAMBULO_FIM      (3u << 28)    /* PACKET3_PREAMBLE_END_CLEAR_STATE */
#define BASE_CE            3u            /* CE_PARTITION_BASE */

static inline uint32_t le32(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }

void gcn_pm4_iniciar(gcn_pm4_t *b, uint32_t *p, uint32_t cap)
{
    b->p = p; b->n = 0; b->cap = cap; b->erro = false;
}

/* ¿Caben «n» palabras? Si no, el paquete no se escribe y el búfer queda marcado. */
static bool cabe(gcn_pm4_t *b, uint32_t n)
{
    if (b->erro || n > b->cap - b->n) { b->erro = true; return false; }
    return true;
}

static inline void pal(gcn_pm4_t *b, uint32_t v) { b->p[b->n++] = v; }

bool gcn_pm4_regs(gcn_pm4_t *b, uint32_t reg, const uint32_t *v, uint32_t n)
{
    uint32_t op, ini;
    if (reg >= GCN_REG_CONTEXTO_INI && reg < GCN_REG_CONTEXTO_FIM) { op = GCN_PM4_SET_CONTEXT_REG; ini = GCN_REG_CONTEXTO_INI; }
    else if (reg >= GCN_REG_SH_INI && reg < GCN_REG_SH_FIM) { op = GCN_PM4_SET_SH_REG; ini = GCN_REG_SH_INI; }
    else if (reg >= GCN_REG_UCONFIG_INI && reg < GCN_REG_UCONFIG_FIM) { op = GCN_PM4_SET_UCONFIG_REG; ini = GCN_REG_UCONFIG_INI; }
    else { b->erro = true; return false; }
    /* Todos dentro del mismo rango. */
    uint32_t fim = op == GCN_PM4_SET_CONTEXT_REG ? GCN_REG_CONTEXTO_FIM : op == GCN_PM4_SET_SH_REG ? GCN_REG_SH_FIM : GCN_REG_UCONFIG_FIM;
    if (!n || n > fim - reg || !cabe(b, 2u + n)) { b->erro = true; return false; }
    pal(b, GCN_PM4(op, n));
    pal(b, reg - ini);
    for (uint32_t i = 0; i < n; i++) pal(b, v[i]);
    return true;
}

bool gcn_pm4_reg(gcn_pm4_t *b, uint32_t reg, uint32_t v) { return gcn_pm4_regs(b, reg, &v, 1); }

bool gcn_pm4_reg_idx(gcn_pm4_t *b, uint32_t reg, uint32_t idx, uint32_t v)
{
    uint32_t n = b->n;
    if (idx > 15u) { b->erro = true; return false; }
    if (!gcn_pm4_regs(b, reg, &v, 1)) return false;
    b->p[n + 1u] |= idx << 28;
    return true;
}

bool gcn_pm4_nop(gcn_pm4_t *b, uint32_t n)
{
    if (!n || !cabe(b, n)) return n == 0;
    if (n == 1) { pal(b, GCN_PM4_NOP_1); return true; }
    pal(b, GCN_PM4(GCN_PM4_NOP, n - 2u));
    for (uint32_t i = 1; i < n; i++) pal(b, 0);
    return true;
}

static bool pacote(gcn_pm4_t *b, uint32_t op, const uint32_t *corpo, uint32_t n)
{
    if (!n || !cabe(b, 1u + n)) return false;
    pal(b, GCN_PM4(op, n - 1u));
    for (uint32_t i = 0; i < n; i++) pal(b, corpo[i]);
    return true;
}

bool gcn_pm4_preambulo(gcn_pm4_t *b, bool inicio)
{
    uint32_t c = inicio ? PREAMBULO_INICIO : PREAMBULO_FIM;
    return pacote(b, GCN_PM4_PREAMBLE_CNTL, &c, 1);
}

bool gcn_pm4_controle_contexto(gcn_pm4_t *b)
{
    const uint32_t c[2] = { 0x80000000u, 0x80000000u };   /* LOAD_ENABLE y SHADOW_ENABLE con todo a 0 */
    return pacote(b, GCN_PM4_CONTEXT_CONTROL, c, 2);
}

bool gcn_pm4_limpar_estado(gcn_pm4_t *b)
{
    uint32_t c = 0;
    return pacote(b, GCN_PM4_CLEAR_STATE, &c, 1);
}

bool gcn_pm4_base_ce(gcn_pm4_t *b)
{
    const uint32_t c[3] = { BASE_CE, 0x8000u, 0x8000u };
    return pacote(b, GCN_PM4_SET_BASE, c, 3);
}

bool gcn_pm4_evento(gcn_pm4_t *b, uint32_t tipo, uint32_t indice)
{
    uint32_t c = (tipo & 0x3Fu) | (indice & 0xFu) << 8;
    return pacote(b, GCN_PM4_EVENT_WRITE, &c, 1);
}

bool gcn_pm4_evento_end(gcn_pm4_t *b, uint32_t tipo, uint32_t indice, uint64_t end)
{
    if ((end & 7u) || (end >> 48)) { b->erro = true; return false; }
    const uint32_t c[3] = { (tipo & 0x3Fu) | (indice & 0xFu) << 8, (uint32_t)end, (uint32_t)(end >> 32) };
    return pacote(b, GCN_PM4_EVENT_WRITE, c, 3);
}

bool gcn_pm4_valla(gcn_pm4_t *b, uint64_t end, uint32_t seq)
{
    if ((end & 3u) || (end >> 48)) { b->erro = true; return false; }
    const uint32_t c[5] = {
        EOP_TCL1 | EOP_TC | EOP_TC_WB | GCN_EV_CACHE_FLUSH_AND_INV_TS | 5u << 8,   /* EVENT_INDEX(5): EOP */
        (uint32_t)end,
        ((uint32_t)(end >> 32) & 0xFFFFu) | EOP_DADOS_32,                          /* INT_SEL(0): sin interrupción */
        seq, 0
    };
    return pacote(b, GCN_PM4_EVENT_WRITE_EOP, c, 5);
}

bool gcn_pm4_escrever(gcn_pm4_t *b, uint64_t end, const uint32_t *v, uint32_t n)
{
    if ((end & 3u) || (end >> 48) || !n || n > 0x3FF0u || !cabe(b, 4u + n)) { b->erro = true; return false; }
    pal(b, GCN_PM4(GCN_PM4_WRITE_DATA, 2u + n));
    pal(b, WD_DST_MEM_ASYNC | WD_CONFIRMAR);   /* ENGINE_SEL 0: el ME */
    pal(b, (uint32_t)end);
    pal(b, (uint32_t)(end >> 32));
    for (uint32_t i = 0; i < n; i++) pal(b, v[i]);
    return true;
}

bool gcn_pm4_desenhar(gcn_pm4_t *b, uint32_t nvert)
{
    if (!nvert || !cabe(b, 2u + 2u + 3u)) { b->erro = true; return false; }
    uint32_t z = 0, um = 1;
    const uint32_t d[2] = { nvert, GCN_DI_AUTO_INDEX };
    return pacote(b, GCN_PM4_INDEX_TYPE, &z, 1) && pacote(b, GCN_PM4_NUM_INSTANCES, &um, 1) &&
           pacote(b, GCN_PM4_DRAW_INDEX_AUTO, d, 2);
}

bool gcn_pm4_desenhar_idx(gcn_pm4_t *b, uint64_t mc, uint32_t max, uint32_t n) { return gcn_pm4_desenhar_idx_t(b, mc, max, n, false); }

/* D642: lo mismo con índices de 16 o de 32 bits (VGT_INDEX_32 = 1). */
bool gcn_pm4_desenhar_idx_t(gcn_pm4_t *b, uint64_t mc, uint32_t max, uint32_t n, bool de32)
{
    if (!n || n > max || (mc & (de32 ? 3u : 1u)) || (mc >> 40) || !cabe(b, 2u + 2u + 6u)) { b->erro = true; return false; }
    uint32_t z = de32 ? 1u : 0u, um = 1;
    const uint32_t d[5] = { max, (uint32_t)mc, (uint32_t)(mc >> 32), n, 0u /* DI_SRC_SEL_DMA */ };
    return pacote(b, GCN_PM4_INDEX_TYPE, &z, 1) && pacote(b, GCN_PM4_NUM_INSTANCES, &um, 1) &&
           pacote(b, GCN_PM4_DRAW_INDEX_2, d, 5);
}

bool gcn_pm4_inicio_gfx(gcn_pm4_t *b, uint32_t rc, uint32_t rc1)
{
    const uint32_t r[2] = { rc, rc1 };
    return gcn_pm4_preambulo(b, true) && gcn_pm4_controle_contexto(b) && gcn_pm4_regs(b, GCN_mmPA_SC_RASTER_CONFIG, r, 2) &&
           gcn_pm4_preambulo(b, false) && gcn_pm4_limpar_estado(b) && gcn_pm4_base_ce(b);
}

bool gcn_pm4_prova_scratch(gcn_pm4_t *b, uint32_t v) { return gcn_pm4_reg(b, GCN_mmSCRATCH_REG0, v); }

bool gcn_pm4_escrever_reg(gcn_pm4_t *b, uint32_t reg, uint32_t v, bool pfp)
{
    if (!reg || reg > 0xFFFFu) { b->erro = true; return false; }
    const uint32_t c[4] = { WD_DST_REG | WD_CONFIRMAR | (pfp ? WD_MOTOR_PFP : 0u), reg, 0, v };
    return pacote(b, GCN_PM4_WRITE_DATA, c, 4);
}

bool gcn_pm4_copiar_reg(gcn_pm4_t *b, uint32_t reg, uint64_t end)
{
    if (!reg || reg > 0xFFFFu || (end & 3u) || (end >> 48)) { b->erro = true; return false; }
    const uint32_t c[5] = { 0u | WD_DST_MEM_ASYNC | WD_CONFIRMAR, reg, 0, (uint32_t)end, (uint32_t)(end >> 32) };
    return pacote(b, GCN_PM4_COPY_DATA, c, 5);
}

uint32_t gcn_cp_rb_cntl(uint32_t bytes)
{
    if (bytes < 4096u || bytes > (8u << 20) || (bytes & (bytes - 1u))) return 0;
    uint32_t bufsz = 0;
    while ((8u << bufsz) < bytes) bufsz++;                  /* order_base_2(bytes / 8) */
    return bufsz | (bufsz - 2u) << 8 | 3u << 15 | 1u << 22; /* RB_BUFSZ, RB_BLKSZ, MTYPE 3, MIN_IB_AVAILSZ 1 */
}

static void carregar_um(const gcn_cp_io_t *io, uint32_t addr, uint32_t data, const gcn_fw_t *f, const uint8_t *b)
{
    io->wr(io->ctx, addr, 0);
    for (uint32_t i = 0; i < f->ucode_bytes / 4u; i++) io->wr(io->ctx, data, le32(b + f->ucode_desloc + 4u * i));
    io->wr(io->ctx, addr, f->versao);
}

void gcn_cp_carregar(const gcn_cp_io_t *io, const gcn_fw_t *pfp, const uint8_t *bpfp, const gcn_fw_t *ce,
                     const uint8_t *bce, const gcn_fw_t *me, const uint8_t *bme)
{
    io->wr(io->ctx, GCN_mmCP_ME_CNTL, io->rd(io->ctx, GCN_mmCP_ME_CNTL) | GCN_CP_ME_CNTL_PARADO);
    if (io->pausa_us) io->pausa_us(io->ctx, 50);   /* como gfx_v8_0_cp_gfx_enable(false) */
    carregar_um(io, GCN_mmCP_PFP_UCODE_ADDR, GCN_mmCP_PFP_UCODE_DATA, pfp, bpfp);
    carregar_um(io, GCN_mmCP_CE_UCODE_ADDR, GCN_mmCP_CE_UCODE_DATA, ce, bce);
    carregar_um(io, GCN_mmCP_ME_RAM_WADDR, GCN_mmCP_ME_RAM_DATA, me, bme);
}

bool gcn_cp_carregar_rlc(const gcn_cp_io_t *io, const gcn_fw_t *rlc, const uint8_t *brlc)
{
    if (io->rd(io->ctx, GCN_mmRLC_CNTL) & GCN_RLC_F32) return false;
    carregar_um(io, GCN_mmRLC_GPM_UCODE_ADDR, GCN_mmRLC_GPM_UCODE_DATA, rlc, brlc);
    return true;
}

/* ---- D625: relojes, RLC y reinicio del CP (ver gcn_pm4.h) ---- */
static void pausa(const gcn_cp_io_t *io, uint32_t us) { if (io->pausa_us) io->pausa_us(io->ctx, us); }

void gcn_gfx_relogios_fixar(const gcn_cp_io_t *io, gcn_gfx_relogios_t *a)
{
    a->mgcg = io->rd(io->ctx, GCN_mmRLC_CGTT_MGCG_OVERRIDE);
    a->cgcg = io->rd(io->ctx, GCN_mmRLC_CGCG_CGLS_CTRL);
    a->pg = io->rd(io->ctx, GCN_mmRLC_PG_CNTL);
    a->poll_cntl = io->rd(io->ctx, GCN_mmCP_RB_WPTR_POLL_CNTL);
    /* Orden de gfx_v8_0_init_golden_registers + gfx_v8_0_rlc_resume (4.13): MGCG forzado, CGCG fuera, PG fuera. */
    io->wr(io->ctx, GCN_mmRLC_CGTT_MGCG_OVERRIDE, GCN_MGCG_OVERRIDE_TODO);
    io->wr(io->ctx, GCN_mmRLC_CGCG_CGLS_CTRL, a->cgcg & ~GCN_RLC_CGCG_CGLS);
    io->wr(io->ctx, GCN_mmRLC_PG_CNTL, 0);
    io->wr(io->ctx, GCN_mmCP_RB_WPTR_POLL_CNTL, GCN_WPTR_POLL_CNTL_CZ);
    pausa(io, 50);
}

void gcn_gfx_relogios_devolver(const gcn_cp_io_t *io, const gcn_gfx_relogios_t *a)
{
    io->wr(io->ctx, GCN_mmRLC_PG_CNTL, a->pg);
    io->wr(io->ctx, GCN_mmRLC_CGCG_CGLS_CTRL, a->cgcg);
    io->wr(io->ctx, GCN_mmRLC_CGTT_MGCG_OVERRIDE, a->mgcg);
    io->wr(io->ctx, GCN_mmCP_RB_WPTR_POLL_CNTL, a->poll_cntl);
}

/* ---- D637: el «clock gating» del GFX (ver gcn_pm4.h) ---- */
static const char *cg_copia(char *m, uint32_t nm, const char *t)
{
    uint32_t i = 0;
    if (!m || !nm) return t;
    for (; t[i] && i + 1u < nm; i++) m[i] = t[i];
    m[i] = 0;
    return t;
}

/* Espera con tope a que (reg & masc) == v. Devuelve las vueltas (GCN_CG_VOLTAS si no llegó). */
static uint32_t cg_esperar(const gcn_cp_io_t *io, uint32_t reg, uint32_t masc, uint32_t v)
{
    for (uint32_t k = 0; k < GCN_CG_VOLTAS; k++) {
        if ((io->rd(io->ctx, reg) & masc) == v) return k;
        pausa(io, 10);
    }
    return GCN_CG_VOLTAS;
}

/* iceland_enter_rlc_safe_mode / exit: CMD con el mensaje 1 (entrar) o 0 (salir); el microcódigo del RLC baja CMD. Si
 * no lo baja se retira la petición y se devuelve false. */
static bool cg_seguro(const gcn_cp_io_t *io, gcn_cg_t *e, bool entrar)
{
    io->wr(io->ctx, GCN_mmRLC_SAFE_MODE, GCN_RLC_SEGURO_CMD | (entrar ? 1u << 1 : 0u));
    uint32_t k = 0;
    if (entrar) {
        /* Linux espera primero a que el GFX tenga energía y reloj (si no llega, sigue). */
        k = cg_esperar(io, GCN_mmRLC_GPM_STAT, GCN_GPM_GFX_ENERGIA | GCN_GPM_GFX_RELOGIO, GCN_GPM_GFX_ENERGIA | GCN_GPM_GFX_RELOGIO);
        if (k == GCN_CG_VOLTAS) k = 0;
    }
    uint32_t c = cg_esperar(io, GCN_mmRLC_SAFE_MODE, GCN_RLC_SEGURO_CMD, 0);
    if (entrar && k + c > e->seguro_voltas) e->seguro_voltas = k + c;
    if (c == GCN_CG_VOLTAS) { io->wr(io->ctx, GCN_mmRLC_SAFE_MODE, 0); return false; }
    return true;
}

/* gfx_v8_0_wait_for_rlc_serdes (Carrizo: un SE y un SH). GRBM_GFX_INDEX queda en difusión, como lo deja Linux. */
static void cg_serdes_livre(const gcn_cp_io_t *io, gcn_cg_t *e)
{
    e->esperas++;
    io->wr(io->ctx, GCN_mmGRBM_GFX_INDEX, 0x40000000u);   /* SE 0, SH 0, todas las instancias */
    uint32_t a = cg_esperar(io, GCN_mmRLC_SERDES_CU_BUSY, 0xFFFFFFFFu, 0);
    io->wr(io->ctx, GCN_mmGRBM_GFX_INDEX, 0xE0000000u);
    uint32_t b = a == GCN_CG_VOLTAS ? a : cg_esperar(io, GCN_mmRLC_SERDES_NONCU_BUSY, GCN_SERDES_NONCU_OCUPADO, 0);
    if (a == GCN_CG_VOLTAS || b == GCN_CG_VOLTAS) e->esgotadas++;
}

/* gfx_v8_0_send_serdes_cmd (la rama de Carrizo): la orden «cmd» (1 poner, 0 quitar) al registro «reg» del BPM de todos. */
static void cg_serdes(const gcn_cp_io_t *io, uint32_t reg, uint32_t cmd)
{
    io->wr(io->ctx, GCN_mmGRBM_GFX_INDEX, 0xE0000000u);
    io->wr(io->ctx, GCN_mmRLC_SERDES_WR_CU_MASK, 0xFFFFFFFFu);
    io->wr(io->ctx, GCN_mmRLC_SERDES_WR_NONCU_MASK, 0xFFFFFFFFu);
    uint32_t d = io->rd(io->ctx, GCN_mmRLC_SERDES_WR_CTRL);
    d &= ~(0x1000u | 0x2000u | 0x400u | 0x800u | 0x4000u | 0x100u | 0x200u | 0x8000u | 0x03FF0000u | 0xF0000000u | 0x04000000u);
    d |= 0x08000000u | cmd << 16 | reg << 28 | 0xFFu;
    io->wr(io->ctx, GCN_mmRLC_SERDES_WR_CTRL, d);
}
enum { BPM_CGLS_EN = 0, BPM_CGLS_ON, BPM_CGCG_OVERRIDE, BPM_MGCG_OVERRIDE };

static void cg_mudar(const gcn_cp_io_t *io, uint32_t reg, uint32_t tirar, uint32_t por)
{
    uint32_t a = io->rd(io->ctx, reg), d = (a & ~tirar) | por;
    if (a != d) io->wr(io->ctx, reg, d);
}

uint32_t gcn_cg_ler(const gcn_cp_io_t *io)
{
    uint32_t f = 0, d = io->rd(io->ctx, GCN_mmRLC_CGTT_MGCG_OVERRIDE);
    if (!(d & GCN_MGCG_OV_MGCG)) f |= GCN_CG_MGCG;
    d = io->rd(io->ctx, GCN_mmRLC_CGCG_CGLS_CTRL);
    if (d & 1u) f |= GCN_CG_CGCG;
    if (d & 2u) f |= GCN_CG_CGLS;
    d = io->rd(io->ctx, GCN_mmCGTS_SM_CTRL_REG);
    if (!(d & 0x00200000u)) f |= GCN_CG_CGTS;
    if (!(d & 0x00400000u)) f |= GCN_CG_CGTS_LS;
    if (io->rd(io->ctx, GCN_mmRLC_MEM_SLP_CNTL) & 1u) f |= GCN_CG_RLC_LS;
    if (io->rd(io->ctx, GCN_mmCP_MEM_SLP_CNTL) & 1u) f |= GCN_CG_CP_LS;
    return f;
}

/* El camino de vuelta de Linux (primero CGCG/CGLS, después MGCG/MGLS/CGTS) y los registros como estaban. */
static bool cg_apagar(const gcn_cp_io_t *io, gcn_cg_t *e)
{
    bool ok = true;
    /* gfx_v8_0_update_coarse_grain_clock_gating(false) */
    if (cg_seguro(io, e, true)) {
        cg_mudar(io, GCN_mmCP_INT_CNTL_RING0, GCN_CP_INT_REPOSO, e->o_int & GCN_CP_INT_REPOSO);
        cg_mudar(io, GCN_mmRLC_CGTT_MGCG_OVERRIDE, 0, GCN_MGCG_OV_CGCG | GCN_MGCG_OV_CGLS);
        for (int i = 0; i < 4; i++) (void)io->rd(io->ctx, GCN_mmCB_CGTT_SCLK_CTRL);   /* despierta el CGCG */
        cg_serdes_livre(io, e);
        cg_serdes(io, BPM_CGCG_OVERRIDE, 1);
        cg_serdes_livre(io, e);
        cg_serdes(io, BPM_CGLS_EN, 0);
        cg_mudar(io, GCN_mmRLC_CGCG_CGLS_CTRL, GCN_RLC_CGCG_CGLS, 0);
        cg_serdes_livre(io, e);
        if (!cg_seguro(io, e, false)) ok = false;
    } else ok = false;
    /* gfx_v8_0_update_medium_grain_clock_gating(false) */
    if (ok && cg_seguro(io, e, true)) {
        cg_mudar(io, GCN_mmRLC_CGTT_MGCG_OVERRIDE, 0, GCN_MGCG_OV_CPF | GCN_MGCG_OV_RLC | GCN_MGCG_OV_MGCG | GCN_MGCG_OV_GRBM);
        cg_mudar(io, GCN_mmRLC_MEM_SLP_CNTL, 1u, 0);
        cg_mudar(io, GCN_mmCP_MEM_SLP_CNTL, 1u, 0);
        cg_mudar(io, GCN_mmCGTS_SM_CTRL_REG, 0, 0x00200000u | 0x00400000u);
        cg_serdes_livre(io, e);
        cg_serdes(io, BPM_MGCG_OVERRIDE, 1);
        pausa(io, 50);
        cg_serdes_livre(io, e);
        if (!cg_seguro(io, e, false)) ok = false;
    } else ok = false;
    /* Y cada registro como antes de encender (aunque el RLC no haya contestado: son los valores que ya funcionaban). */
    io->wr(io->ctx, GCN_mmRLC_CGCG_CGLS_CTRL, e->o_cgcg);
    io->wr(io->ctx, GCN_mmRLC_CGTT_MGCG_OVERRIDE, e->o_mgcg);
    io->wr(io->ctx, GCN_mmCGTS_SM_CTRL_REG, e->o_cgts);
    io->wr(io->ctx, GCN_mmRLC_MEM_SLP_CNTL, e->o_rlc_slp);
    io->wr(io->ctx, GCN_mmCP_MEM_SLP_CNTL, e->o_cp_slp);
    io->wr(io->ctx, GCN_mmCP_INT_CNTL_RING0, e->o_int);
    io->wr(io->ctx, GCN_mmGRBM_GFX_INDEX, e->o_indice);
    e->ligado = false;
    e->com_int = false;
    e->estado = gcn_cg_ler(io);
    return ok;
}

bool gcn_cg_ligar(const gcn_cp_io_t *io, gcn_cg_t *e, bool com_int, char *m, uint32_t nm)
{
    if (e->ligado) return true;
    e->esperas = e->esgotadas = e->seguro_voltas = 0;
    if (!(io->rd(io->ctx, GCN_mmRLC_CNTL) & GCN_RLC_F32)) { cg_copia(m, nm, "el RLC esta parado: sin el no hay «clock gating»"); return false; }
    e->o_mgcg = io->rd(io->ctx, GCN_mmRLC_CGTT_MGCG_OVERRIDE);
    e->o_cgcg = io->rd(io->ctx, GCN_mmRLC_CGCG_CGLS_CTRL);
    e->o_cgts = io->rd(io->ctx, GCN_mmCGTS_SM_CTRL_REG);
    e->o_rlc_slp = io->rd(io->ctx, GCN_mmRLC_MEM_SLP_CNTL);
    e->o_cp_slp = io->rd(io->ctx, GCN_mmCP_MEM_SLP_CNTL);
    e->o_int = io->rd(io->ctx, GCN_mmCP_INT_CNTL_RING0);
    e->o_indice = io->rd(io->ctx, GCN_mmGRBM_GFX_INDEX);
    if (e->o_mgcg == 0xFFFFFFFFu && e->o_cgcg == 0xFFFFFFFFu && e->o_cgts == 0xFFFFFFFFu) {
        cg_copia(m, nm, "los registros del RLC leen todo unos: no se toca");
        return false;
    }
    /* 1. gfx_v8_0_update_medium_grain_clock_gating(true): MGCG, MGLS (RLC y CP) y CGTS. */
    if (!cg_seguro(io, e, true)) { cg_copia(m, nm, "el RLC no contesta al modo seguro: no se escribe nada"); return false; }
    e->ligado = true;
    cg_mudar(io, GCN_mmRLC_MEM_SLP_CNTL, 0, 1u);
    cg_mudar(io, GCN_mmCP_MEM_SLP_CNTL, 0, 1u);
    cg_mudar(io, GCN_mmRLC_CGTT_MGCG_OVERRIDE, GCN_MGCG_OV_CPF | GCN_MGCG_OV_RLC | GCN_MGCG_OV_MGCG, 0);   /* APU: GRBM se queda */
    cg_serdes_livre(io, e);
    cg_serdes(io, BPM_MGCG_OVERRIDE, 0);
    io->wr(io->ctx, GCN_mmCGTS_SM_CTRL_REG, GCN_CGTS_LIGADO_CZ);
    pausa(io, 50);
    cg_serdes_livre(io, e);
    if (!cg_seguro(io, e, false)) { (void)cg_apagar(io, e); cg_copia(m, nm, "el RLC no sale del modo seguro tras el MGCG: deshecho"); return false; }
    /* 2. gfx_v8_0_update_coarse_grain_clock_gating(true): CGCG y CGLS. */
    if (!cg_seguro(io, e, true)) { (void)cg_apagar(io, e); cg_copia(m, nm, "el RLC no entra en el modo seguro para el CGCG: deshecho"); return false; }
    cg_mudar(io, GCN_mmRLC_CGTT_MGCG_OVERRIDE, GCN_MGCG_OV_CGCG, 0);
    cg_serdes_livre(io, e);
    cg_serdes(io, BPM_CGCG_OVERRIDE, 0);
    cg_serdes_livre(io, e);
    cg_serdes(io, BPM_CGLS_EN, 1);
    cg_mudar(io, GCN_mmRLC_CGTT_MGCG_OVERRIDE, GCN_MGCG_OV_CGLS, 0);
    io->wr(io->ctx, GCN_mmRLC_CGCG_CGLS_CTRL, GCN_CGCG_OURO_CZ | GCN_RLC_CGCG_CGLS);
    if (com_int) { cg_mudar(io, GCN_mmCP_INT_CNTL_RING0, 0, GCN_CP_INT_REPOSO); e->com_int = true; }
    cg_serdes_livre(io, e);
    if (!cg_seguro(io, e, false)) { (void)cg_apagar(io, e); cg_copia(m, nm, "el RLC no sale del modo seguro tras el CGCG: deshecho"); return false; }
    e->estado = gcn_cg_ler(io);
    const uint32_t todo = GCN_CG_MGCG | GCN_CG_CGCG | GCN_CG_CGLS | GCN_CG_CGTS | GCN_CG_CGTS_LS | GCN_CG_RLC_LS | GCN_CG_CP_LS;
    if ((e->estado & todo) != todo) {
        (void)cg_apagar(io, e);
        cg_copia(m, nm, "lo escrito no se lee de vuelta (algun registro no se queda): deshecho");
        return false;
    }
    return true;
}

bool gcn_cg_desligar(const gcn_cp_io_t *io, gcn_cg_t *e, char *m, uint32_t nm)
{
    if (!e->ligado) return true;
    if (!cg_apagar(io, e)) { cg_copia(m, nm, "el RLC no contesto al modo seguro al apagar; los registros, como estaban"); return false; }
    return true;
}

void gcn_rlc_parar(const gcn_cp_io_t *io)
{
    io->wr(io->ctx, GCN_mmRLC_CNTL, io->rd(io->ctx, GCN_mmRLC_CNTL) & ~GCN_RLC_F32);
    pausa(io, 50);
}

bool gcn_rlc_arrancar(const gcn_cp_io_t *io, const gcn_fw_t *rlc, const uint8_t *brlc)
{
    if (io->rd(io->ctx, GCN_mmRLC_CNTL) & GCN_RLC_F32) return false;
    uint32_t sr = io->rd(io->ctx, GCN_mmGRBM_SOFT_RESET);   /* gfx_v8_0_rlc_reset */
    io->wr(io->ctx, GCN_mmGRBM_SOFT_RESET, sr | GCN_GRBM_REINICIO_RLC);
    pausa(io, 50);
    io->wr(io->ctx, GCN_mmGRBM_SOFT_RESET, sr & ~GCN_GRBM_REINICIO_RLC);
    pausa(io, 50);
    if (rlc && brlc && !gcn_cp_carregar_rlc(io, rlc, brlc)) return false;   /* D629: sin él, ya lo cargó el SMU */
    io->wr(io->ctx, GCN_mmRLC_CNTL, io->rd(io->ctx, GCN_mmRLC_CNTL) | GCN_RLC_F32);   /* gfx_v8_0_rlc_start */
    pausa(io, 50);
    return true;
}

uint32_t gcn_cp_reinicio_bits(uint32_t g, uint32_t g2)
{
    /* GRBM_STATUS: PA, SC, BCI, SX, TA, VGT, DB, CB, GDS, SPI, IA, IA_NO_DMA, CP, CP_COHERENCY. */
    const uint32_t gfx = 0x02000000u | 0x01000000u | 0x00800000u | 0x00100000u | 0x00004000u | 0x00020000u | 0x04000000u |
                         0x40000000u | 0x00008000u | 0x00400000u | 0x00080000u | 0x00040000u | 0x20000000u | 0x10000000u;
    /* GRBM_STATUS2: CPF, CPC, CPG. */
    const uint32_t cpx = 0x10000000u | 0x20000000u | 0x40000000u;
    uint32_t b = 0;
    if (g != 0xFFFFFFFFu && (g & gfx)) b |= GCN_GRBM_REINICIO_CP | GCN_GRBM_REINICIO_GFX;
    if (g2 != 0xFFFFFFFFu && (g2 & cpx)) b |= GCN_GRBM_REINICIO_CPF | GCN_GRBM_REINICIO_CPC | GCN_GRBM_REINICIO_CPG;
    return b;
}

void gcn_cp_reiniciar(const gcn_cp_io_t *io, uint32_t bits)
{
    if (!bits) return;
    uint32_t gm = io->rd(io->ctx, GCN_mmGMCON_DEBUG);
    io->wr(io->ctx, GCN_mmGMCON_DEBUG, gm | GCN_GMCON_GFX_PARAR);
    pausa(io, 50);
    uint32_t sr = io->rd(io->ctx, GCN_mmGRBM_SOFT_RESET);
    io->wr(io->ctx, GCN_mmGRBM_SOFT_RESET, sr | bits);
    (void)io->rd(io->ctx, GCN_mmGRBM_SOFT_RESET);
    pausa(io, 50);
    io->wr(io->ctx, GCN_mmGRBM_SOFT_RESET, sr & ~bits);
    (void)io->rd(io->ctx, GCN_mmGRBM_SOFT_RESET);
    io->wr(io->ctx, GCN_mmGMCON_DEBUG, gm & ~GCN_GMCON_GFX_PARAR);
    pausa(io, 50);
}

static void juntar(char *m, uint32_t nm, uint32_t *k, const char *s)
{
    if (*k && *k + 1u < nm) m[(*k)++] = ' ';
    while (*s && *k + 1u < nm) m[(*k)++] = *s++;
    m[*k] = 0;
}

void gcn_cp_stat_nomes(uint32_t v, char *m, uint32_t nm)
{
    static const char *const nome[32] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, "ROQ_RING", "ROQ_INDIRECT1", "ROQ_INDIRECT2", "ROQ_STATE", "DC", "ATCL2IU", "PFP",
        "MEQ", "ME", "QUERY", "SEMAPHORE", "INTERRUPT", "SURFACE_SYNC", "DMA", "RCIU", "SCRATCH_RAM", "CPC_CPG", "CE",
        "TCIU", "ROQ_CE_RING", "ROQ_CE_INDIRECT1", "ROQ_CE_INDIRECT2", "CP" };
    uint32_t k = 0;
    if (!nm) return;
    m[0] = 0;
    for (int b = 31; b >= 0; b--)
        if (v & (1u << b)) juntar(m, nm, &k, nome[b] ? nome[b] : "?");
    if (!k) juntar(m, nm, &k, "nada");
}

void gcn_cp_parado_nomes(uint32_t v, char *m, uint32_t nm)
{
    static const char *const nome[32] = {
        "RBIU_TO_DMA_NOT_RDY", 0, "RBIU_TO_SEM_NOT_RDY", 0, "RBIU_TO_MEMWR_NOT_RDY", 0, 0, 0, 0, 0, "ME_HAS_ACTIVE_CE_BUFFER_FLAG",
        "ME_HAS_ACTIVE_DE_BUFFER_FLAG", "ME_STALLED_ON_TC_WR_CONFIRM", "ME_STALLED_ON_ATOMIC_RTN_DATA", "ME_WAITING_ON_TC_READ_DATA",
        "ME_WAITING_ON_REG_READ_DATA", 0, 0, 0, 0, 0, 0, 0, "RCIU_WAITING_ON_GDS_FREE", "RCIU_WAITING_ON_GRBM_FREE",
        "RCIU_WAITING_ON_VGT_FREE", "RCIU_STALLED_ON_ME_READ", "RCIU_STALLED_ON_DMA_READ", "RCIU_STALLED_ON_APPEND_READ",
        "RCIU_HALTED_BY_REG_VIOLATION", 0, 0 };
    uint32_t k = 0;
    if (!nm) return;
    m[0] = 0;
    for (int b = 0; b < 32; b++)
        if (v & (1u << b)) juntar(m, nm, &k, nome[b] ? nome[b] : "?");
    if (!k) juntar(m, nm, &k, "nada");
}

const char *gcn_pm4_nome(uint32_t h)
{
    if (h == 0xDEADBEEFu) return "ninguna";   /* D629: lo que da *_HEADER_DUMP sin paquetes (745 G3) */
    if ((h >> 30) != 3u) return h ? "?" : "ninguna";
    switch ((h >> 8) & 0xFFu) {
    case GCN_PM4_NOP:             return "NOP";
    case GCN_PM4_SET_BASE:        return "SET_BASE";
    case GCN_PM4_CLEAR_STATE:     return "CLEAR_STATE";
    case GCN_PM4_CONTEXT_CONTROL: return "CONTEXT_CONTROL";
    case GCN_PM4_WRITE_DATA:      return "WRITE_DATA";
    case GCN_PM4_COPY_DATA:       return "COPY_DATA";
    case GCN_PM4_EVENT_WRITE:     return "EVENT_WRITE";
    case GCN_PM4_EVENT_WRITE_EOP: return "EVENT_WRITE_EOP";
    case GCN_PM4_PREAMBLE_CNTL:   return "PREAMBLE_CNTL";
    case GCN_PM4_SET_CONTEXT_REG: return "SET_CONTEXT_REG";
    case GCN_PM4_SET_SH_REG:      return "SET_SH_REG";
    case GCN_PM4_SET_UCONFIG_REG: return "SET_UCONFIG_REG";
    default:                      return "?";
    }
}

/* ---- D629: registros de oro, lectura de vuelta del microcódigo y diagnóstico del CP (ver gcn_pm4.h) ---- */

/* (registro, máscara, valor) de Linux 4.13/6.6 gfx_v8_0.c: cz_golden_common_all (GRBM_GFX_INDEX en difusión primero,
 * como hace cz_mgcg_cgcg_init) y cz_golden_settings_a11 sin RLC_CGCG_CGLS_CTRL; GRBM_CNTL.READ_TIMEOUT de
 * gfx_v8_0_gpu_init. GB_ADDR_CONFIG va aparte (gcn_gfx_ouro_aplicar). */
static const uint32_t ouro_cz[][3] = {
    { GCN_mmGRBM_GFX_INDEX,          0xFFFFFFFFu, 0xE0000000u },
    { GCN_mmGRBM_CNTL,               0x000000FFu, 0x000000FFu },
    { GCN_mmCB_HW_CONTROL_3,         0x00000040u, 0x00000040u },
    { GCN_mmDB_DEBUG2,               0xF00FFFFFu, 0x00000400u },
    { GCN_mmGB_GPU_ID,               0x0000000Fu, 0x00000000u },
    { GCN_mmPA_SC_ENHANCE,           0xFFFFFFFFu, 0x00000001u },
    { GCN_mmPA_SC_LINE_STIPPLE_STATE, 0x0000FF0Fu, 0x00000000u },
    { GCN_mmSQ_RANDOM_WAVE_PRI,      0x001FFFFFu, 0x000006FDu },
    { GCN_mmTA_CNTL_AUX,             0x000F000Fu, 0x00010000u },
    { GCN_mmTCC_CTRL,                0x00100000u, 0xF31FFF7Fu },
    { GCN_mmTCC_EXE_DISABLE,         0x00000002u, 0x00000002u },
    { GCN_mmTCP_ADDR_CONFIG,         0x0000000Fu, 0x000000F3u },
    { GCN_mmTCP_CHAN_STEER_LO,       0xFFFFFFFFu, 0x00001302u },
    { GCN_mmPA_SC_RASTER_CONFIG,     0xFFFFFFFFu, 0x00000002u },
    { GCN_mmPA_SC_RASTER_CONFIG_1,   0xFFFFFFFFu, 0x00000000u },
    { GCN_mmSPI_RES_RESERVE_CU_0,    0xFFFFFFFFu, 0x00000800u },
    { GCN_mmSPI_RES_RESERVE_CU_1,    0xFFFFFFFFu, 0x00000800u },
    { GCN_mmSPI_RES_RESERVE_EN_CU_0, 0xFFFFFFFFu, 0x00007FBFu },
    { GCN_mmSPI_RES_RESERVE_EN_CU_1, 0xFFFFFFFFu, 0x00007FAFu },
};

static const char *const ouro_nomes[] = {
    "GRBM_GFX_INDEX", "GRBM_CNTL", "CB_HW_CONTROL_3", "DB_DEBUG2", "GB_GPU_ID", "PA_SC_ENHANCE", "PA_SC_LINE_STIPPLE_STATE",
    "SQ_RANDOM_WAVE_PRI", "TA_CNTL_AUX", "TCC_CTRL", "TCC_EXE_DISABLE", "TCP_ADDR_CONFIG", "TCP_CHAN_STEER_LO",
    "PA_SC_RASTER_CONFIG", "PA_SC_RASTER_CONFIG_1", "SPI_RESOURCE_RESERVE_CU_0", "SPI_RESOURCE_RESERVE_CU_1",
    "SPI_RESOURCE_RESERVE_EN_CU_0", "SPI_RESOURCE_RESERVE_EN_CU_1",
};

const char *gcn_gfx_ouro_nome(uint32_t reg)
{
    if (reg == GCN_mmGB_ADDR_CONFIG) return "GB_ADDR_CONFIG";
    for (uint32_t i = 0; i < sizeof ouro_cz / sizeof ouro_cz[0]; i++) if (ouro_cz[i][0] == reg) return ouro_nomes[i];
    return "?";
}

static void ouro_um(const gcn_cp_io_t *io, gcn_gfx_ouro_t *o, uint32_t reg, uint32_t v)
{
    if (o->n >= GCN_OURO_MAX) return;
    uint32_t a = io->rd(io->ctx, reg);
    o->reg[o->n] = reg; o->antes[o->n] = a; o->depois[o->n] = v;
    o->n++;
    io->wr(io->ctx, reg, v);
}

uint32_t gcn_gfx_ouro_aplicar(const gcn_cp_io_t *io, gcn_gfx_ouro_t *o)
{
    o->n = 0;
    for (uint32_t i = 0; i < sizeof ouro_cz / sizeof ouro_cz[0]; i++) {
        uint32_t reg = ouro_cz[i][0], mask = ouro_cz[i][1], val = ouro_cz[i][2];
        uint32_t v = mask == 0xFFFFFFFFu ? val : (io->rd(io->ctx, reg) & ~mask) | val;
        ouro_um(io, o, reg, v);
    }
    /* GB_ADDR_CONFIG (gfx_v8_0_gpu_init lo pone igual en GB, HDP y DMIF). Aquí no se tocan HDP ni DMIF (los usan la
     * CPU y la pantalla, que ya funcionan) y GB solo si la BIOS lo dejó a 0, con el de oro. Revisión (tercera prueba en
     * el 745 G3): la regla de antes («si no es igual que el del HDP, el del HDP») cambió el 22010001 de la BIOS, que ya
     * era el de oro, por 2011003 (el HDP del 745 G3 vale 42011003 y no tiene el mismo reparto). */
    if (io->rd(io->ctx, GCN_mmGB_ADDR_CONFIG) == 0) ouro_um(io, o, GCN_mmGB_ADDR_CONFIG, GCN_GB_ADDR_CONFIG_CZ);
    uint32_t mudados = 0;
    for (uint32_t i = 0; i < o->n; i++) if (o->antes[i] != o->depois[i]) mudados++;
    return mudados;
}

void gcn_gfx_ouro_devolver(const gcn_cp_io_t *io, gcn_gfx_ouro_t *o)
{
    while (o->n) {
        o->n--;
        io->wr(io->ctx, o->reg[o->n], o->antes[o->n]);
    }
}

void gcn_cp_ler_de_volta(const gcn_cp_io_t *io, uint32_t addr, uint32_t data, const gcn_fw_t *f, const uint8_t *b, gcn_cp_lido_t *r)
{
    *r = (gcn_cp_lido_t){ 0, f->ucode_bytes / 4u, 0xFFFFFFFFu, 0, 0, { 0, 0, 0, 0 }, 0, 0xFFFFFFFFu, false };
    io->wr(io->ctx, addr, 0);
    for (uint32_t i = 0; i < r->total; i++) {
        uint32_t v = io->rd(io->ctx, data), e = le32(b + f->ucode_desloc + 4u * i);
        if (i < 4u) r->amostra[i] = v;
        if (v == e) r->iguais++;
        else if (r->primeira == 0xFFFFFFFFu) { r->primeira = i; r->lido = v; r->esperado = e; }
    }
    r->addr_fim = io->rd(io->ctx, addr);   /* ¿avanza ADDR al leer? (si sigue en 0, las lecturas no avanzan) */
    io->wr(io->ctx, addr, f->versao);
    if (r->total < 4u || r->iguais == r->total) return;
    /* ¿Lo leído es siempre la última palabra escrita? (DATA no lee la memoria del microcódigo: da lo último escrito) */
    uint32_t ult = le32(b + f->ucode_desloc + 4u * (r->total - 1u));
    r->eco = r->amostra[0] == ult && r->amostra[1] == ult && r->amostra[2] == ult && r->amostra[3] == ult;
    /* ¿Las cuatro primeras lecturas están seguidas en otro sitio de la imagen? (lectura desplazada) */
    for (uint32_t k = 1; k + 4u <= r->total; k++) {
        uint32_t j = 0;
        while (j < 4u && le32(b + f->ucode_desloc + 4u * (k + j)) == r->amostra[j]) j++;
        if (j == 4u) { r->desvio = k; break; }
    }
}


int gcn_cp_diagnosticar(const gcn_cp_foto_t *f, char *m, uint32_t nm)
{
    uint32_t pedidos = (f->csf_stat >> 8) & 0x1FFu, roq = f->roq_avail & 0x7FFu;
    uint32_t roq_r = f->roq_rb & 0x3FFu, roq_w = (f->roq_rb >> 16) & 0x3FFu;
    /* 0xDEADBEEF también es «de tipo 3» (los dos bits altos a 1): es lo que dan los *_HEADER_DUMP sin ningún paquete. */
    bool dados = roq || roq_r != roq_w;
    bool cab_pfp = (f->h_pfp >> 30) == 3u && f->h_pfp != 0xDEADBEEFu, cab_me = (f->h_me >> 30) == 3u && f->h_me != 0xDEADBEEFu;
    bool busca = pedidos || (f->cpf_stalled & 1u);   /* CPF_STALLED_STAT1.RING_FETCHING_DATA */
    uint32_t k = 0;
    if (!nm) return GCN_DIAG_INCERTO;
    m[0] = 0;
    if (!f->cp_stat && f->rptr == f->wptr) { juntar(m, nm, &k, "parado y sin nada pendiente"); return GCN_DIAG_VAZIO; }
    if (busca && !dados && !cab_pfp && !cab_me) {
        juntar(m, nm, &k, "el CP pidio el anillo a la memoria y no le llega nada (cola del PFP vacia, ninguna cabecera):"
                          " falla el camino de lectura del CP (TC/MC: TCC_CTRL, TCP_CHAN_STEER, GB_ADDR_CONFIG, GMCON_DEBUG),"
                          " no el microcodigo");
        return GCN_DIAG_SEM_DADOS;
    }
    if (dados && !cab_pfp && (f->cp_stat & 0x8000u) && !(f->cp_stat & 0x20000u)) {
        juntar(m, nm, &k, "el anillo esta en la cola del PFP y el PFP no lo toma (ninguna cabecera, ME quieto): el PFP no"
                          " arranca (microcodigo, o espera algo del RLC o del CE)");
        return GCN_DIAG_PFP_PARADO;
    }
    if (cab_pfp || cab_me) {
        juntar(m, nm, &k, "se quedo en un paquete: PFP");
        juntar(m, nm, &k, gcn_pm4_nome(f->h_pfp));
        juntar(m, nm, &k, "ME");
        juntar(m, nm, &k, gcn_pm4_nome(f->h_me));
        return GCN_DIAG_PACOTE;
    }
    juntar(m, nm, &k, "sin conclusion: mirar CSF_STAT, ROQ_AVAIL y ROQ_RB_STAT");
    return GCN_DIAG_INCERTO;
}
