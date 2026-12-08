// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_gfx_unidad.c - prueba en el PC del arranque del anillo GFX de Carrizo (D625, h623).
 *
 * Compila el driver de verdad (kernel/dispositivos/acel_gcn_gfx.c) con unos stubs mínimos (tests/gcn_gfx_stub) sobre
 * un banco de registros y un CP de software, y comprueba:
 *   1. los paquetes del arranque (gfx_v8_0_cp_gfx_start sin la tabla vi_cs_data) palabra a palabra, la prueba del
 *      registro, los nombres de CP_STAT (0x90008200 del 745 G3) y los bits del reinicio (gfx_v8_0_check_soft_reset);
 *   2. «modelo 745 G3»: un CP que se cuelga (PFP ocupado, CP_STAT 90008200, RPTR 0x88) si arranca con el RLC parado,
 *      el CGCG o el PG encendidos, o sin CP_RB_WPTR_POLL_ADDR; con la secuencia de D625 pasa las tres pruebas y al parar
 *      todo vuelve a lo de la BIOS;
 *   3. un CP que se cuelga siempre: el driver falla con plazo, reinicia el CP (GMCON_DEBUG y GRBM_SOFT_RESET) y deja
 *      todos los registros que tocó como estaban (CP parado y sin colgar);
 *   4. la copia del puntero de escritura en memoria es siempre igual al registro;
 *   5. (D629) el CP de la segunda prueba del 745 G3: con los relojes y el RLC ya como Linux, el CPF pide el anillo y no
 *      le llega nada (CPF_STALLED_STAT1 = RING_FETCHING_DATA, CSF_STAT con lecturas pedidas, cola vacía, cabeceras
 *      deadbeef) mientras el TCC/TCP no tengan los valores de oro de Carrizo; con ellos pasa. La conclusión del
 *      diagnóstico («no le llega nada» / «el PFP no lo toma» / paquete), los registros de oro y GB_ADDR_CONFIG, el
 *      microcódigo leído de vuelta, y que todo vuelve a lo de la BIOS (también el MEC y GMCON_DEBUG);
 *   6. (D629, tercera prueba) el CP que solo arranca con el microcódigo cargado por el SMU y el GFX mantenido encendido:
 *      la tabla de la carga (tareas CE, PFP, ME y RLC_G con sus imágenes en la zona), el RLC parado mientras carga y
 *      encendido después sin cargarlo, y al soltar las funciones del SMU como estaban; y lo mismo con la carga que falla;
 *   7. (D629, cuarta prueba) las variantes de las pruebas 0 y 1 (SET_UCONFIG_REG, WRITE_DATA a registro por el ME y por
 *      el PFP, a la memoria, la valla y COPY_DATA): un CP que consume SET_UCONFIG_REG sin escribirlo (lo del 745 G3) falla
 *      sin colgarse y dice cuáles llegan; otro en el que solo llega tras el arranque del GFX arranca; y las preguntas al
 *      RLC (reloj y modo seguro).
 *   8. (D634, h630) el primer triángulo: los sombreadores palabra a palabra y en un intérprete de la ISA escrito aparte, la
 *      tabla del estado, los paquetes, la comprobación de los píxeles, y el driver con una GPU de software que rasteriza
 *      con el estado que recibe: sale; el dibujo cuelga el CP (anillo parado y todo como estaba); la GPU no escribe nada;
 *      los píxeles solo llegan con SURFACE_SYNC; sale reflejado; sale de otro color.
 * Primer argumento: la carpeta firmware/ (el microcódigo de verdad de linux-firmware 20241110).
 *   gcc -DR600_ANFITRION -Itests/gcn_gfx_stub -Ikernel/inc tests/gcn_gfx_unidad.c kernel/dispositivos/acel_gcn_gfx.c
 *       kernel/dispositivos/gcn_pm4.c kernel/dispositivos/gcn_sdma.c kernel/dispositivos/gcn_isa.c
 *       kernel/dispositivos/gcn_tri.c ... */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "acel2d.h"
#include "console.h"
#include "gcn_gfx.h"
#include "gcn_isa.h"
#include "gcn_pm4.h"
#include "gcn_tri.h"

static int falhas;
#define OK(c, ...) do { if (!(c)) { falhas++; printf("FALLO %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---------------------------------------------------------------- el registro del kernel */
static char registro[1 << 16];
static size_t reg_n;
void klog(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char l[512];
    int nl = vsnprintf(l, sizeof l, fmt, ap);
    va_end(ap);
    /* D629: el klog del kernel corta a 512 (con el fin de línea): ninguna línea del driver debe llegar. */
    if (nl >= (int)sizeof l - 1) { falhas++; printf("FALLO: linea del registro de %d caracteres (el kernel corta a 511): %.80s...\n", nl, l); }
    if (getenv("GCN_GFX_VERBOSO")) fputs(l, stdout);
    size_t n = strlen(l);
    if (reg_n + n < sizeof registro) { memcpy(registro + reg_n, l, n); reg_n += n; registro[reg_n] = 0; }
}

/* ---------------------------------------------------------------- registros y memoria */
static uint32_t regs[0x10000];                 /* en palabras: el BAR 5 */
static uint32_t zona[GCN_GFX_BYTES / 4];        /* la zona del GFX (BAR 0) */
#define MC_ZONA 0xF4008F0000ull
#define CTRL_DW (GCN_GFX_CTRL / 4u)

static uint64_t reloj_us;
static int modelo;              /* 1: el CP del 745 G3; 2: se cuelga siempre; 3 (D629): no le llega el anillo nunca;
                                 * 4 (D629): le llega pero el PFP no lo toma; 5 (D629, tercera prueba): el PFP solo lo
                                 * toma con el microcódigo cargado por el SMU y el GFX mantenido encendido; 6 (D629,
                                 * cuarta prueba): consume SET_UCONFIG_REG y no lo escribe; 7: SET_UCONFIG_REG solo
                                 * llega tras CLEAR_STATE */
static bool smu_mantido, smu_carregou, smu_falha;
static int smu_soltos, smu_cargas;
static uint32_t smu_mascara;
static bool colgado, estava_parado = true, condicoes_ok;
static uint32_t rptr, wptr_distintos, reinicios, pacotes_vistos;
static bool sem_gpu;            /* 3c: todo unos, el CP simulado no hace nada */
static bool inicio_visto;       /* D629: un CLEAR_STATE desde que arrancó el CP */
static bool rlc_mudo;           /* D629: el microcódigo del RLC no contesta al modo seguro */
static int modos_seguros;

/* D634: la GPU de software del triángulo. gpu_modo: 0 dibuja; 1 el dibujo cuelga el CP; 2 lo consume y no escribe nada;
 * 3 los píxeles solo llegan a la memoria con SURFACE_SYNC; 4 dibuja reflejado en y; 5 escribe otro color. */
static int gpu_modo;
static uint32_t gpu_desenhos, gpu_sincronias, gpu_ondas_ruins;
static uint32_t wd_prim, wd_param;      /* lo que le llegó al repartidor de trabajo (solo con índice 1) */
static uint64_t gpu_estat[11];          /* los contadores de la tubería */
static uint32_t gpu_pendente[GCN_TRI_PIXELS];
static bool gpu_ha_pendente;
static void gpu_desenhar(void);
static void gpu_descarregar(void);

static uint32_t *mem(uint64_t mc)
{
    if (mc < MC_ZONA || mc >= MC_ZONA + GCN_GFX_BYTES || (mc & 3u)) return NULL;
    return &zona[(mc - MC_ZONA) / 4u];
}

/* Las tres formas de colgarse. «sem_dados» (D629, lo del 745 G3 del 2026-12-04 tarde): el CPF pidió el anillo y no
 * llega; «pfp_parado»: llegó (0x88 palabras en la cola) y el PFP no lo toma; si no, el PFP en un CLEAR_STATE. */
static void colgar_como(int forma)
{
    colgado = true;
    regs[GCN_mmCP_STAT] = 0x90008200u;
    regs[GCN_mmGRBM_STATUS] |= 0xA0000000u;
    regs[GCN_mmGRBM_STATUS2] |= 0x50000000u;
    regs[GCN_mmCP_RB0_RPTR] = 0x88u;
    regs[GCN_mmCP_CPF_STATUS] = 0x94000223u;
    regs[GCN_mmCP_CPF_STALLED_STAT1] = 1u;
    regs[GCN_mmCP_PFP_HEADER_DUMP] = regs[GCN_mmCP_ME_HEADER_DUMP] = regs[GCN_mmCP_CE_HEADER_DUMP] = 0xDEADBEEFu;
    if (forma == 1) { regs[GCN_mmCP_CSF_STAT] = 0x00001104u; regs[GCN_mmCP_ROQ_AVAIL] = 0; regs[GCN_mmCP_ROQ_RB_STAT] = 0; }
    else if (forma == 2) { regs[GCN_mmCP_CSF_STAT] = 0; regs[GCN_mmCP_ROQ_AVAIL] = 0x80u; regs[GCN_mmCP_ROQ_RB_STAT] = 0x00800000u; }
    else regs[GCN_mmCP_PFP_HEADER_DUMP] = GCN_PM4(GCN_PM4_CLEAR_STATE, 0);
}
static void colgar(void) { colgar_como(0); }

/* D629: el TCC/TCP con lo de Linux (si no, el CP de la segunda prueba del 745 G3 no recibe el anillo). */
static bool ouro_ok(void)
{
    return regs[GCN_mmTCP_CHAN_STEER_LO] == 0x1302u && (regs[GCN_mmTCC_CTRL] & 0xF31FFF7Fu) == 0xF31FFF7Fu &&
           (regs[GCN_mmTCP_ADDR_CONFIG] & 0xFFu) == 0xF3u && regs[GCN_mmGRBM_GFX_INDEX] == 0xE0000000u &&
           regs[GCN_mmGB_ADDR_CONFIG] == GCN_GB_ADDR_CONFIG_CZ && (regs[GCN_mmCP_MEC_CNTL] & GCN_MEC_PARADO) == GCN_MEC_PARADO &&
           !(regs[GCN_mmGMCON_DEBUG] & GCN_GMCON_GFX_PARAR);
}


/* Lo que haría el CP hasta ahora: el reinicio, el arranque (con las condiciones del modelo) y los paquetes. */
static void cp_passo(void)
{
    if (sem_gpu) return;
    /* D629: el RLC: el contador de reloj y el modo seguro (lo contesta su microcódigo, si corre). */
    if (regs[GCN_mmRLC_CAPTURAR_RELOGIO] & 1u) { regs[GCN_mmRLC_RELOGIO_LSB] = (uint32_t)(reloj_us * 800u); regs[GCN_mmRLC_CAPTURAR_RELOGIO] = 0; }
    if ((regs[GCN_mmRLC_SAFE_MODE] & GCN_RLC_SEGURO_CMD) && (regs[GCN_mmRLC_CNTL] & GCN_RLC_F32) && !rlc_mudo) {
        regs[GCN_mmRLC_SAFE_MODE] &= ~GCN_RLC_SEGURO_CMD;
        if (regs[GCN_mmRLC_SAFE_MODE] & 0x1Eu) modos_seguros++;
    }
    if (regs[GCN_mmGRBM_SOFT_RESET] & (GCN_GRBM_REINICIO_CP | GCN_GRBM_REINICIO_CPF | GCN_GRBM_REINICIO_CPG)) {
        if (!(regs[GCN_mmGMCON_DEBUG] & GCN_GMCON_GFX_PARAR)) OK(0, "reinicio del CP sin GMCON_DEBUG.GFX_STALL");
        if (colgado) reinicios++;
        colgado = false;
        regs[GCN_mmCP_STAT] = 0;
        regs[GCN_mmGRBM_STATUS] &= ~0xA0000000u;
        regs[GCN_mmGRBM_STATUS2] &= ~0x50000000u;
        regs[GCN_mmCP_RB0_RPTR] = 0;
        rptr = 0;
        return;
    }
    bool parado = (regs[GCN_mmCP_ME_CNTL] & GCN_CP_ME_CNTL_PARADO) != 0;
    if (estava_parado && !parado) {
        /* El momento del arranque: lo que hace Linux antes (gfx_v8_0_hw_init). */
        condicoes_ok = (regs[GCN_mmRLC_CNTL] & GCN_RLC_F32) && !(regs[GCN_mmRLC_CGCG_CGLS_CTRL] & GCN_RLC_CGCG_CGLS) &&
                       regs[GCN_mmRLC_PG_CNTL] == 0 && regs[GCN_mmRLC_CGTT_MGCG_OVERRIDE] == GCN_MGCG_OVERRIDE_TODO &&
                       mem(((uint64_t)regs[GCN_mmCP_RB_WPTR_POLL_ADDR_HI] << 32) | regs[GCN_mmCP_RB_WPTR_POLL_ADDR_LO]) != NULL;
        rptr = 0;
        inicio_visto = false;
        /* D634: el contexto con el que arranca el CP no está limpio (CLEAR_STATE sin la tabla): basura en todo. */
        for (uint32_t i = GCN_REG_CONTEXTO_INI; i < GCN_REG_CONTEXTO_FIM; i++) regs[i] = 0x5EBA5u ^ (i * 2654435761u);
    }
    estava_parado = parado;
    if (parado || colgado) return;
    uint32_t w = regs[GCN_mmCP_RB0_WPTR], ndw = GCN_GFX_ANEL_BYTES / 4u;
    uint32_t *wmem = mem(((uint64_t)regs[GCN_mmCP_RB_WPTR_POLL_ADDR_HI] << 32) | regs[GCN_mmCP_RB_WPTR_POLL_ADDR_LO]);
    if (wmem && *wmem != w) wptr_distintos++;
    if (rptr == w) return;
    if (modelo == 2 || !condicoes_ok) { colgar(); return; }
    if (modelo == 3 || (modelo == 1 && !ouro_ok())) { colgar_como(1); return; }
    if (modelo == 4) { colgar_como(2); return; }
    if (modelo >= 5 && (!ouro_ok() || !smu_carregou || !smu_mantido)) { colgar_como(2); return; }
    uint64_t base = (uint64_t)regs[GCN_mmCP_RB0_BASE] << 8 | (uint64_t)regs[GCN_mmCP_RB0_BASE_HI] << 40;
    uint32_t *anel = mem(base);
    if (!anel) { colgar(); return; }
    while (rptr != w) {
        uint32_t h = anel[rptr];
        if (h == GCN_PM4_NOP_1) { rptr = (rptr + 1u) & (ndw - 1u); continue; }
        uint32_t op = (h >> 8) & 0xFFu, n = ((h >> 16) & 0x3FFFu) + 1u, c[64];
        for (uint32_t i = 0; i < n && i < 64; i++) c[i] = anel[(rptr + 1u + i) & (ndw - 1u)];
        pacotes_vistos++;
        regs[GCN_mmCP_ME_HEADER_DUMP] = h;
        if (op == GCN_PM4_CLEAR_STATE) inicio_visto = true;
        bool uconfig = modelo != 6 && (modelo != 7 || inicio_visto);
        if (op == GCN_PM4_SET_UCONFIG_REG && uconfig) for (uint32_t i = 1; i < n; i++) regs[GCN_REG_UCONFIG_INI + (c[0] & 0xFFFFu) + i - 1u] = c[i];
        /* D634: el repartidor de trabajo solo recibe el tipo de primitiva si llega con índice 1. */
        if (op == GCN_PM4_SET_UCONFIG_REG && (c[0] & 0xFFFFu) == GCN_mmVGT_PRIMITIVE_TYPE - GCN_REG_UCONFIG_INI) wd_prim = (c[0] >> 28) == 1u ? c[1] : 0u;
        if (op == GCN_PM4_WRITE_DATA && ((c[0] >> 8) & 0xFu) == 0u) {   /* D629: a un registro */
            for (uint32_t i = 3; i < n; i++) regs[(c[1] + i - 3u) & 0xFFFFu] = c[i];
        } else if (op == GCN_PM4_WRITE_DATA) {
            uint32_t *d = mem((uint64_t)c[1] | (uint64_t)c[2] << 32);
            for (uint32_t i = 3; d && i < n; i++) d[i - 3u] = c[i];
        }
        if (op == GCN_PM4_COPY_DATA && (c[0] & 0xFu) == 0u && ((c[0] >> 8) & 0xFu) == 5u) {   /* D629: registro -> memoria */
            uint32_t *d = mem((uint64_t)c[3] | (uint64_t)c[4] << 32);
            if (d) *d = regs[c[1] & 0xFFFFu];
        }
        /* D634: los registros de contexto y de sombreadores, el dibujo y SURFACE_SYNC. */
        if (op == GCN_PM4_SET_CONTEXT_REG) for (uint32_t i = 1; i < n; i++) regs[GCN_REG_CONTEXTO_INI + (c[0] & 0xFFFFu) + i - 1u] = c[i];
        if (op == GCN_PM4_SET_CONTEXT_REG && (c[0] & 0xFFFFu) == GCN_mmIA_MULTI_VGT_PARAM - GCN_REG_CONTEXTO_INI) wd_param = (c[0] >> 28) == 1u ? c[1] : 0u;
        if (op == GCN_PM4_EVENT_WRITE && n == 3u && (c[0] & 0x3Fu) == GCN_EV_SAMPLE_PIPELINESTAT && ((c[0] >> 8) & 0xFu) == 2u) {
            uint32_t *d = mem((uint64_t)c[1] | (uint64_t)c[2] << 32);
            for (uint32_t i = 0; d && i < 11u; i++) { d[2u * i] = (uint32_t)gpu_estat[i]; d[2u * i + 1u] = (uint32_t)(gpu_estat[i] >> 32); }
        }
        if (op == GCN_PM4_SET_SH_REG) for (uint32_t i = 1; i < n; i++) regs[GCN_REG_SH_INI + c[0] + i - 1u] = c[i];
        if (op == GCN_PM4_DRAW_INDEX_AUTO) {
            gpu_desenhos++;
            if (gpu_modo == 1) { colgar(); regs[GCN_mmCP_RB0_RPTR] = rptr; return; }
            if (c[0] == 3u && c[1] == GCN_DI_AUTO_INDEX) gpu_desenhar();
        }
        if (op == GCN_PM4_SURFACE_SYNC) { gpu_sincronias++; gpu_descarregar(); }
        if (op == GCN_PM4_EVENT_WRITE_EOP) {
            uint32_t *d = mem((uint64_t)c[1] | (uint64_t)(c[2] & 0xFFFFu) << 32);
            if (d) *d = c[3];
        }
        rptr = (rptr + 1u + n) & (ndw - 1u);
    }
    regs[GCN_mmCP_RB0_RPTR] = rptr;
    uint32_t *rmem = mem(((uint64_t)regs[GCN_mmCP_RB0_RPTR_ADDR_HI] << 32) | regs[GCN_mmCP_RB0_RPTR_ADDR]);
    if (rmem) *rmem = rptr;
}

/* ---------------------------------------------------------------- D634: la GPU de software
 * Un intérprete mínimo de la ISA de GCN 3 (lo que usan gcn_isa_vs_id y gcn_isa_ps_plano: VOP1 mov y cvt_f32_u32, VOP2
 * and y add_f32, VOP3 cvt_pkrtz_f16_f32, EXP y s_endpgm), escrito aparte del codificador, y un rasterizador de un
 * triángulo con el estado que dejó el driver (ventana, recorte, máscaras, formato y destino). */
typedef struct { uint32_t v[16], s[16], pos[4], mrt[4]; bool tem_pos, tem_mrt, compr; } onda_t;
static float de_bits(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
static uint32_t a_bits(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }
static uint32_t meio_de(uint32_t b)    /* float -> medio float, truncando (números normales pequeños y 0) */
{
    if (!(b & 0x7FFFFFFFu)) return 0;
    int e = (int)((b >> 23) & 0xFFu) - 127 + 15;
    if (e <= 0) return 0;
    if (e >= 31) return 0x7C00u;
    return (b >> 31) << 15 | (uint32_t)e << 10 | ((b >> 13) & 0x3FFu);
}
static float meio_para(uint32_t h)
{
    uint32_t e = (h >> 10) & 0x1Fu;
    if (!e) return 0.0f;
    float f = (1.0f + (float)(h & 0x3FFu) / 1024.0f);
    for (int i = (int)e; i < 15; i++) f *= 0.5f;
    for (int i = 15; i < (int)e; i++) f *= 2.0f;
    return (h & 0x8000u) ? -f : f;
}
static bool origem(const onda_t *o, uint32_t src, const uint32_t **pc, uint32_t *v)
{
    static const float consts[8] = { 0.5f, -0.5f, 1.0f, -1.0f, 2.0f, -2.0f, 4.0f, -4.0f };
    if (src >= 256u) { if (src - 256u > 15u) return false; *v = o->v[src - 256u]; }
    else if (src < 16u) *v = o->s[src];
    else if (src >= 128u && src <= 192u) *v = src - 128u;
    else if (src >= 193u && src <= 208u) *v = (uint32_t)-(int32_t)(src - 192u);
    else if (src >= 240u && src <= 247u) *v = a_bits(consts[src - 240u]);
    else if (src == 255u) *v = *(*pc)++;
    else return false;
    return true;
}
static bool correr(const uint32_t *pc, onda_t *o)
{
    for (int passo = 0; passo < 64; passo++) {
        uint32_t w = *pc++, a, b;
        if (w == 0xBF810000u) return true;                              /* s_endpgm */
        if ((w >> 26) == 0x31u) {                                       /* EXP */
            uint32_t w1 = *pc++, dst = (w >> 4) & 0x3Fu, vs[4] = { w1 & 0xFFu, (w1 >> 8) & 0xFFu, (w1 >> 16) & 0xFFu, w1 >> 24 };
            for (int i = 0; i < 4; i++) {
                if (vs[i] > 15u) return false;
                if (dst == 12u) o->pos[i] = o->v[vs[i]];
                if (dst == 0u) o->mrt[i] = o->v[vs[i]];
            }
            if (dst == 12u) o->tem_pos = (w & 0xFu) == 0xFu;
            if (dst == 0u) { o->tem_mrt = (w & 0xFu) == 0xFu; o->compr = (w >> 10) & 1u; }
        } else if ((w >> 26) == 0x34u) {                                /* VOP3 */
            uint32_t w1 = *pc++, d = w & 0xFFu;
            if (((w >> 16) & 0x3FFu) != 0x296u || d > 15u || !origem(o, w1 & 0x1FFu, &pc, &a) || !origem(o, (w1 >> 9) & 0x1FFu, &pc, &b)) return false;
            o->v[d] = meio_de(a) | meio_de(b) << 16;
        } else if ((w >> 25) == 0x3Fu) {                                /* VOP1 */
            uint32_t d = (w >> 17) & 0xFFu, op = (w >> 9) & 0xFFu;
            if (d > 15u || !origem(o, w & 0x1FFu, &pc, &a)) return false;
            if (op == 1u) o->v[d] = a;
            else if (op == 6u) o->v[d] = a_bits((float)a);
            else return false;
        } else if (!(w >> 31)) {                                        /* VOP2 */
            uint32_t d = (w >> 17) & 0xFFu, op = w >> 25, v1 = (w >> 9) & 0xFFu;
            if (d > 15u || v1 > 15u || !origem(o, w & 0x1FFu, &pc, &a)) return false;
            b = o->v[v1];
            if (op == 0x13u) o->v[d] = a & b;
            else if (op == 0x01u) o->v[d] = a_bits(de_bits(a) + de_bits(b));
            else return false;
        } else return false;
    }
    return false;
}

static void gpu_descarregar(void)
{
    uint32_t *alvo = mem((uint64_t)regs[GCN_mmCB_COLOR0_BASE] << 8);
    if (!gpu_ha_pendente || !alvo) return;
    for (uint32_t i = 0; i < GCN_TRI_PIXELS; i++)
        if (gpu_pendente[i]) alvo[i] = gpu_pendente[i];
    gpu_ha_pendente = false;
}

static void gpu_desenhar(void)
{
    if ((wd_prim != GCN_PRIM_TRIANGULOS && !(gpu_modo == 6 && wd_prim == GCN_PRIM_RETANGULOS)) || !(wd_param & 0x00100000u)) return;   /* sin tipo de primitiva (o sin WD_SWITCH_ON_EOP), nada */
    gpu_estat[GCN_ESTAT_IA_VERT] += 3; gpu_estat[GCN_ESTAT_IA_PRIM] += 1;
    if (gpu_modo == 2) return;
    /* Lo que tiene que estar puesto para que salga un píxel. */
    bool estado_ok = ((regs[0xA202] >> 4) & 7u) == 1u && regs[0xA08E] == 0xFu && regs[0xA08F] == 0xFu && regs[0xA30E] && regs[0xA30F] &&
                     regs[0xA083] == 0xFFFFu && (regs[0x2C07] & 0xFFFFu) && (regs[0x2C46] & 0xFFFFu) && regs[0xA2D5] == 0 &&
                     regs[GCN_mmGB_TILE_MODE8] == GCN_TILE_LINEAR_ALINHADO &&
                     (regs[0xA31D] & 0x1Fu) == 8u && ((regs[GCN_mmCB_COLOR0_INFO] >> 2) & 0x1Fu) == 0x0Au && regs[0xA1C5] == 4u &&
                     regs[0xA319] == 7u && regs[0xA010] == 0 && regs[0xA200] == 0 && regs[0xA206] == 0x43Fu && regs[GCN_mmPA_SC_FIFO_SIZE] &&
                     ((regs[0x2C0B] >> 1) & 0x1Fu) == 4u && regs[GCN_mmGRBM_GFX_INDEX] == 0xE0000000u;
    /* Lo que no está en la tabla del driver tiene que haber quedado a 0 (aquí, unos cuantos que matarían el dibujo). */
    estado_ok = estado_ok && regs[0xA08D] == 0 && regs[0xA10C] == 0 && regs[0xA2F5] == 0 && regs[0xA2FE] == 0 && regs[0xA020] == 0 &&
                regs[0xA0D4] == 2u && regs[0xA0D5] == 0;
    const uint32_t *vs = mem((uint64_t)regs[GCN_mmSPI_SHADER_PGM_LO_VS] << 8 | (uint64_t)regs[0x2C49] << 40);
    const uint32_t *ps = mem((uint64_t)regs[GCN_mmSPI_SHADER_PGM_LO_PS] << 8 | (uint64_t)regs[0x2C09] << 40);
    uint32_t *alvo = mem((uint64_t)regs[GCN_mmCB_COLOR0_BASE] << 8);
    if (!estado_ok || !vs || !ps || !alvo) { gpu_ondas_ruins++; return; }
    float x[3], y[3];
    for (uint32_t i = 0; i < 3; i++) {
        onda_t o;
        memset(&o, 0, sizeof o);
        o.v[0] = i;                                       /* VGPR_COMP_CNT 0: el índice del vértice */
        if (!correr(vs, &o) || !o.tem_pos || de_bits(o.pos[3]) != 1.0f) { gpu_ondas_ruins++; return; }
        x[i] = de_bits(o.pos[0]) * de_bits(regs[0xA10F]) + de_bits(regs[0xA110]);
        y[i] = de_bits(o.pos[1]) * de_bits(regs[0xA111]) + de_bits(regs[0xA112]);
    }
    onda_t o;
    memset(&o, 0, sizeof o);
    for (uint32_t i = 0; i < 4; i++) o.s[i] = regs[0x2C0C + i];   /* los SGPR de usuario */
    if (!correr(ps, &o) || !o.tem_mrt || !o.compr) { gpu_ondas_ruins++; return; }
    uint32_t cor = 0, canais[4] = { o.mrt[0] & 0xFFFFu, o.mrt[0] >> 16, o.mrt[1] & 0xFFFFu, o.mrt[1] >> 16 };
    for (uint32_t i = 0; i < 4; i++) {
        float f = meio_para(canais[i]) * 255.0f + 0.5f;
        cor |= (uint32_t)(f < 0 ? 0 : f > 255.0f ? 255 : (int)f) << (8u * (gpu_modo == 5 ? 3u - i : i));
    }
    gpu_estat[GCN_ESTAT_VS] += 3; gpu_estat[GCN_ESTAT_C_INV] += 1; gpu_estat[GCN_ESTAT_C_PRIM] += 1;
    if (gpu_modo == 6 && wd_prim != GCN_PRIM_RETANGULOS) return;   /* el triángulo pasa el recorte y no cubre nada (745 G3) */
    uint32_t lx = regs[0xA095] & 0x7FFFu, ly = (regs[0xA095] >> 16) & 0x7FFFu;
    memset(gpu_pendente, 0, sizeof gpu_pendente);
    for (uint32_t py = 0; py < ly && py < GCN_TRI_LADO; py++)
        for (uint32_t px = 0; px < lx && px < GCN_TRI_LADO; px++) {
            float cx_ = (float)px + 0.5f, cy_ = (float)py + 0.5f, e[3];
            for (int k = 0; k < 3; k++) {
                int j = (k + 1) % 3;
                e[k] = (x[j] - x[k]) * (cy_ - y[k]) - (y[j] - y[k]) * (cx_ - x[k]);
            }
            if ((e[0] > 0 && e[1] > 0 && e[2] > 0) || (e[0] < 0 && e[1] < 0 && e[2] < 0)) {
                gpu_pendente[(gpu_modo == 4 ? GCN_TRI_LADO - 1u - py : py) * GCN_TRI_LADO + px] = cor;
                gpu_estat[GCN_ESTAT_PS]++;
            }
        }
    gpu_ha_pendente = true;
    if (gpu_modo != 3) gpu_descarregar();
}

/* Los plazos del driver: cada vuelta es un paso del CP y 1 us. */
void acel_prazo(acel_prazo_t *p, uint32_t ms) { p->restante = ms * 10u; }
bool acel_prazo_esgotado(acel_prazo_t *p) { cp_passo(); reloj_us += 100; return p->restante-- == 0; }
static uint64_t f_tsc(void) { return reloj_us; }
static uint32_t f_us_desde(uint64_t t0) { cp_passo(); reloj_us++; return (uint32_t)(reloj_us - t0); }
static void f_hdp(void) { }
static void f_hdp_inv(void) { cp_passo(); }

static char dir_fw[512];
static uint8_t fw_buf[4][300000];
static int fw_i;
static const uint8_t *f_firmware(const char *rel, uint32_t *n, char *m, int nm)
{
    char c[700];
    snprintf(c, sizeof c, "%s/%s", dir_fw, rel);
    FILE *f = fopen(c, "rb");
    if (!f) { snprintf(m, (size_t)nm, "sin %s", c); return NULL; }
    uint8_t *b = fw_buf[fw_i++ & 3];
    *n = (uint32_t)fread(b, 1, sizeof fw_buf[0], f);
    fclose(f);
    return b;
}

/* Los registros de la BIOS del 745 G3 (dmesg del 2026-12-04; MGCG_OVERRIDE y POLL_CNTL, inventados). */
static const uint32_t lista[] = {
    GCN_mmCP_ME_CNTL, GCN_mmCP_RB0_CNTL, GCN_mmCP_RB0_BASE, GCN_mmCP_RB0_BASE_HI, GCN_mmCP_RB0_RPTR_ADDR,
    GCN_mmCP_RB0_RPTR_ADDR_HI, GCN_mmCP_INT_CNTL_RING0, GCN_mmCP_RB_DOORBELL_CTRL, GCN_mmCP_RB_VMID, GCN_mmCP_RB_WPTR_DELAY,
    GCN_mmCP_MAX_CONTEXT, GCN_mmRLC_CNTL, GCN_mmRLC_CGCG_CGLS_CTRL, GCN_mmRLC_PG_CNTL, GCN_mmRLC_CGTT_MGCG_OVERRIDE,
    GCN_mmCP_RB_WPTR_POLL_CNTL, GCN_mmCP_RB_WPTR_POLL_ADDR_LO, GCN_mmCP_RB_WPTR_POLL_ADDR_HI, GCN_mmGMCON_DEBUG,
    GCN_mmGRBM_SOFT_RESET, GCN_mmCP_STAT, GCN_mmGRBM_STATUS, GCN_mmGRBM_STATUS2, GCN_mmCP_RB0_WPTR,
    /* D629 */
    GCN_mmTCC_CTRL, GCN_mmTCC_EXE_DISABLE, GCN_mmTCP_ADDR_CONFIG, GCN_mmTCP_CHAN_STEER_LO, GCN_mmGRBM_GFX_INDEX, GCN_mmGRBM_CNTL,
    GCN_mmGB_ADDR_CONFIG, GCN_mmHDP_ADDR_CONFIG, GCN_mmCP_MEC_CNTL, GCN_mmPA_SC_RASTER_CONFIG, GCN_mmPA_SC_RASTER_CONFIG_1,
    GCN_mmSPI_RES_RESERVE_EN_CU_0, GCN_mmDB_DEBUG2, GCN_mmTA_CNTL_AUX, GCN_mmSQ_RANDOM_WAVE_PRI,
    GCN_mmRLC_SAFE_MODE,   /* D629, cuarta prueba */
    GCN_mmGB_TILE_MODE8, GCN_mmPA_SC_FIFO_SIZE,   /* D634 */
};
static uint32_t bios[sizeof lista / sizeof lista[0]];

static void bios_745g3(int m)
{
    memset(regs, 0, sizeof regs);
    memset(zona, 0, sizeof zona);
    regs[GCN_mmCP_ME_CNTL] = 0x15000000u; regs[GCN_mmGRBM_STATUS] = 0x3028u; regs[GCN_mmGRBM_STATUS2] = 8u;
    regs[GCN_mmRLC_CNTL] = 0xE06A386Eu; regs[GCN_mmRLC_STAT] = 0xD8581DDCu; regs[GCN_mmCP_RB0_CNTL] = 0x418000u;
    regs[GCN_mmCP_RB0_BASE] = 0xFEDCBAEFu; regs[GCN_mmRLC_CGCG_CGLS_CTRL] = 0x0733E891u; regs[GCN_mmRLC_PG_CNTL] = 0xA000739Du;
    regs[GCN_mmRLC_CGTT_MGCG_OVERRIDE] = 0x00000003u; regs[GCN_mmCP_RB_WPTR_POLL_CNTL] = 0x00400100u;
    regs[GCN_mmCP_RB_WPTR_POLL_ADDR_LO] = 0x12345678u; regs[GCN_mmCP_RB_WPTR_POLL_ADDR_HI] = 0x9Au;
    regs[GCN_mmCP_RB0_RPTR_ADDR] = 0x5B5C0110u; regs[GCN_mmCP_MAX_CONTEXT] = 7u;
    /* D629 (inventados: lo que podría dejar una BIOS que nunca usa el GFX): TCC/TCP sin los de oro, GRBM_GFX_INDEX en
     * una instancia, GB_ADDR_CONFIG a 0 con el del HDP puesto, el MEC suelto y GMCON_DEBUG con GFX_STALL. */
    regs[GCN_mmTCC_CTRL] = 0x00100000u; regs[GCN_mmTCP_CHAN_STEER_LO] = 0x3210u; regs[GCN_mmTCP_ADDR_CONFIG] = 0x200u;
    regs[GCN_mmGRBM_GFX_INDEX] = 0x40000000u; regs[GCN_mmGRBM_CNTL] = 0x18u; regs[GCN_mmGB_ADDR_CONFIG] = 0;
    regs[GCN_mmHDP_ADDR_CONFIG] = 0x22011001u; regs[GCN_mmCP_MEC_CNTL] = 0; regs[GCN_mmGMCON_DEBUG] = 0x00000101u;
    regs[GCN_mmDB_DEBUG2] = 0x12345678u; regs[GCN_mmTA_CNTL_AUX] = 0x000F0F0Fu;
    for (size_t i = 0; i < sizeof lista / sizeof lista[0]; i++) bios[i] = regs[lista[i]];
    gpu_modo = 0; gpu_desenhos = gpu_sincronias = gpu_ondas_ruins = 0; gpu_ha_pendente = false;
    wd_prim = wd_param = 0; memset(gpu_estat, 0, sizeof gpu_estat); gpu_estat[GCN_ESTAT_PS] = 0x1FFFFFFF0ull;   /* un contador que ya venía contando */
    modelo = m; colgado = false; estava_parado = true; condicoes_ok = false; rptr = 0; wptr_distintos = 0; reinicios = 0;
    pacotes_vistos = 0; reg_n = 0; registro[0] = 0;
    smu_mantido = smu_carregou = smu_falha = false; smu_soltos = smu_cargas = 0; smu_mascara = 0;
    inicio_visto = rlc_mudo = false; modos_seguros = 0;
}

static int como_bios(const char *que)
{
    int d = 0;
    for (size_t i = 0; i < sizeof lista / sizeof lista[0]; i++)
        if (regs[lista[i]] != bios[i]) { d++; printf("    %s: registro %x vale %x (BIOS %x)\n", que, lista[i], regs[lista[i]], bios[i]); }
    return d;
}

static int com_rlc_vezes;
static bool com_rlc_rlc_ligado;
static void f_com_rlc(void) { com_rlc_vezes++; com_rlc_rlc_ligado = (regs[GCN_mmRLC_CNTL] & GCN_RLC_F32) && (regs[GCN_mmCP_ME_CNTL] & GCN_CP_ME_CNTL_PARADO); }

static gcn_gfx_ctx_t contexto(void)
{
    return (gcn_gfx_ctx_t){ (volatile uint8_t *)regs, zona, MC_ZONA, true, f_hdp, f_hdp_inv, f_firmware, f_tsc, f_us_desde, f_com_rlc,
                            NULL, NULL, NULL, NULL, NULL };   /* D638: sin memoria para el 3D */
}

/* D629: el SMU de mentira para el GFX. La carga comprueba la tabla que dejó el driver en la zona (JobList, tareas CE, PFP,
 * ME y RLC_G enlazadas, imágenes en la zona con su primera palabra) y que el CP y el RLC estén parados. */
static bool f_smu_manter(char *m, int nm) { (void)m; (void)nm; smu_mantido = true; return true; }
static void f_smu_soltar(void) { smu_mantido = false; smu_soltos++; }
static bool f_smu_carregar(uint64_t toc_mc, uint32_t mascara, char *m, int nm)
{
    static const uint32_t ids[4] = { 2, 3, 4, 8 }, primeira[3] = { 0xD8400022u, 0xCC0003D1u, 0xD8400018u };
    smu_cargas++;
    smu_mascara = mascara;
    uint32_t *t = mem(toc_mc);
    bool ok = t && t[0] == 0xFFFFFFFFu && t[7] == 0xFFFFFFFFu && (regs[GCN_mmCP_ME_CNTL] & GCN_CP_ME_CNTL_PARADO) &&
              !(regs[GCN_mmRLC_CNTL] & GCN_RLC_F32);
    for (uint32_t i = 0; ok && i < 4; i++) {
        uint32_t *w = t + 8u + 4u * i, *img = mem((uint64_t)w[1] << 32 | w[2]);
        ok = (w[0] & 0xFFu) == 1u && ((w[0] >> 8) & 0xFFu) == ids[i] && (w[0] >> 16) == (i < 3u ? i + 1u : 0xFFFFu) && img && w[3] &&
             (i == 3u || img[0] == primeira[i]);
    }
    if (!ok || smu_falha) { snprintf(m, (size_t)nm, "%s", ok ? "el SMU no cargo todo (de mentira)" : "TABLA MAL"); return false; }
    smu_carregou = true;
    return true;
}
static uint32_t f_vid(void) { return 0x58000000u; }
static gcn_gfx_ctx_t contexto_smu(void)
{
    gcn_gfx_ctx_t c = contexto();
    c.smu_gfx_manter = f_smu_manter; c.smu_gfx_soltar = f_smu_soltar; c.smu_carregar = f_smu_carregar; c.vid_gfx = f_vid;
    return c;
}

/* ---------------------------------------------------------------- D629: un banco aparte para lo puro */
static uint32_t b2[0x10000], ucode[3][8192], ucode_pos[3];
static int ucode_de(uint32_t r)
{
    if (r == GCN_mmCP_PFP_UCODE_ADDR || r == GCN_mmCP_PFP_UCODE_DATA) return 0;
    if (r == GCN_mmCP_CE_UCODE_ADDR || r == GCN_mmCP_CE_UCODE_DATA) return 1;
    if (r == GCN_mmCP_ME_RAM_WADDR || r == GCN_mmCP_ME_RAM_DATA) return 2;
    return -1;
}
static bool ucode_dado(uint32_t r) { return r == GCN_mmCP_PFP_UCODE_DATA || r == GCN_mmCP_CE_UCODE_DATA || r == GCN_mmCP_ME_RAM_DATA; }
static uint32_t b2_rd(void *c, uint32_t r)
{
    (void)c;
    int u = ucode_de(r);
    if (u >= 0 && ucode_dado(r)) return ucode[u][ucode_pos[u]++ & 8191u];
    return b2[r];
}
static void b2_wr(void *c, uint32_t r, uint32_t v)
{
    (void)c;
    int u = ucode_de(r);
    if (u >= 0) { if (ucode_dado(r)) ucode[u][ucode_pos[u]++ & 8191u] = v; else ucode_pos[u] = v; }
    b2[r] = v;
}
static const gcn_cp_io_t io2 = { NULL, b2_rd, b2_wr, NULL };

static void puros_d629(void)
{
    /* Los registros de oro: los de máscara entera se escriben tal cual; los otros, (viejo & ~máscara) | valor. */
    gcn_gfx_ouro_t o;
    memset(b2, 0, sizeof b2);
    b2[GCN_mmTCC_CTRL] = 0x00100000u; b2[GCN_mmDB_DEBUG2] = 0xFFFFFFFFu; b2[GCN_mmGRBM_CNTL] = 0x80000018u;
    b2[GCN_mmTCP_ADDR_CONFIG] = 0x205u; b2[GCN_mmGB_ADDR_CONFIG] = 0x22011001u; b2[GCN_mmHDP_ADDR_CONFIG] = 0x22011001u;
    uint32_t n = gcn_gfx_ouro_aplicar(&io2, &o);
    OK(b2[GCN_mmTCC_CTRL] == 0xF31FFF7Fu && b2[GCN_mmDB_DEBUG2] == 0x0FF00400u && b2[GCN_mmGRBM_CNTL] == 0x800000FFu &&
       b2[GCN_mmTCP_ADDR_CONFIG] == 0x2F3u && b2[GCN_mmTCP_CHAN_STEER_LO] == 0x1302u && b2[GCN_mmGRBM_GFX_INDEX] == 0xE0000000u &&
       b2[GCN_mmPA_SC_RASTER_CONFIG] == 2u && b2[GCN_mmSPI_RES_RESERVE_EN_CU_1] == 0x7FAFu && b2[GCN_mmTCC_EXE_DISABLE] == 2u,
       "oro: TCC_CTRL %x DB_DEBUG2 %x GRBM_CNTL %x TCP_ADDR_CONFIG %x", b2[GCN_mmTCC_CTRL], b2[GCN_mmDB_DEBUG2], b2[GCN_mmGRBM_CNTL],
       b2[GCN_mmTCP_ADDR_CONFIG]);
    OK(!strcmp(gcn_gfx_ouro_nome(GCN_mmTCP_CHAN_STEER_LO), "TCP_CHAN_STEER_LO") && !strcmp(gcn_gfx_ouro_nome(GCN_mmGB_ADDR_CONFIG), "GB_ADDR_CONFIG") &&
       !strcmp(gcn_gfx_ouro_nome(GCN_mmSPI_RES_RESERVE_EN_CU_1), "SPI_RESOURCE_RESERVE_EN_CU_1") && !strcmp(gcn_gfx_ouro_nome(1), "?"),
       "nombres de los registros de oro");
    OK(b2[GCN_mmGB_ADDR_CONFIG] == 0x22011001u && o.n == 19 && o.reg[0] == GCN_mmGRBM_GFX_INDEX && n > 10,
       "oro: GB_ADDR_CONFIG puesto no se toca (%u registros, %u cambiados)", o.n, n);
    gcn_gfx_ouro_devolver(&io2, &o);
    OK(b2[GCN_mmTCC_CTRL] == 0x00100000u && b2[GCN_mmDB_DEBUG2] == 0xFFFFFFFFu && b2[GCN_mmGRBM_GFX_INDEX] == 0 && !o.n,
       "oro: todo vuelve");
    /* Tercera prueba en el 745 G3: GB 22010001 (el de oro) y HDP 42011003; la regla de antes lo cambió por el del HDP. */
    b2[GCN_mmGB_ADDR_CONFIG] = 0x22010001u; b2[GCN_mmHDP_ADDR_CONFIG] = 0x42011003u;
    (void)gcn_gfx_ouro_aplicar(&io2, &o);
    OK(b2[GCN_mmGB_ADDR_CONFIG] == 0x22010001u && o.n == 19, "oro: GB_ADDR_CONFIG del 745 G3 no se toca (%x)", b2[GCN_mmGB_ADDR_CONFIG]);
    gcn_gfx_ouro_devolver(&io2, &o);
    b2[GCN_mmGB_ADDR_CONFIG] = 0;
    (void)gcn_gfx_ouro_aplicar(&io2, &o);
    OK(b2[GCN_mmGB_ADDR_CONFIG] == GCN_GB_ADDR_CONFIG_CZ && o.n == 20 && b2[GCN_mmHDP_ADDR_CONFIG] == 0x42011003u,
       "oro: GB a 0 -> el de Carrizo, nunca el del HDP (%x)", b2[GCN_mmGB_ADDR_CONFIG]);
    gcn_gfx_ouro_devolver(&io2, &o);
    OK(b2[GCN_mmGB_ADDR_CONFIG] == 0, "oro: GB_ADDR_CONFIG vuelve");
    /* El microcódigo leído de vuelta: igual si se cargó, con la primera diferencia si no; ADDR acaba en la versión. */
    static uint8_t fw[256 + 64];
    for (uint32_t i = 0; i < 64; i++) fw[256 + i] = (uint8_t)(i * 7u + 1u);
    gcn_fw_t f = { 0 };
    f.ucode_desloc = 256; f.ucode_bytes = 64; f.versao = 225;
    memset(ucode, 0, sizeof ucode);
    gcn_cp_carregar(&io2, &f, fw, &f, fw, &f, fw);
    gcn_cp_lido_t r;
    gcn_cp_ler_de_volta(&io2, GCN_mmCP_PFP_UCODE_ADDR, GCN_mmCP_PFP_UCODE_DATA, &f, fw, &r);
    OK(r.iguais == 16 && r.total == 16 && r.primeira == 0xFFFFFFFFu && ucode_pos[0] == 225 && b2[GCN_mmCP_PFP_UCODE_ADDR] == 225,
       "lectura de vuelta del PFP: %u/%u", r.iguais, r.total);
    ucode[2][5] ^= 0x100u;
    gcn_cp_ler_de_volta(&io2, GCN_mmCP_ME_RAM_WADDR, GCN_mmCP_ME_RAM_DATA, &f, fw, &r);
    OK(r.iguais == 15 && r.primeira == 5 && r.lido == (r.esperado ^ 0x100u), "lectura de vuelta del ME con una palabra mal: %u en %u",
       r.iguais, r.primeira);
    /* Lectura desplazada (lo del 745 G3: lo leído son palabras de más adelante de la imagen): se dice dónde. */
    memmove(ucode[1], ucode[1] + 3, 13 * 4);
    gcn_cp_ler_de_volta(&io2, GCN_mmCP_CE_UCODE_ADDR, GCN_mmCP_CE_UCODE_DATA, &f, fw, &r);
    OK(r.desvio == 3 && r.amostra[0] == (uint32_t)fw[256 + 12] + ((uint32_t)fw[256 + 13] << 8) + ((uint32_t)fw[256 + 14] << 16) +
       ((uint32_t)fw[256 + 15] << 24) && r.addr_fim == 0, "lectura desplazada: desde %x (primera %x)", r.desvio, r.amostra[0]);
    /* El diagnóstico con las fotos de las tres formas de colgarse. */
    char m[300];
    gcn_cp_foto_t sd = { 0x90008200u, 0x1104u, 0, 0, 0, 0, 1u, 0xDEADBEEFu, 0xDEADBEEFu, 0xDEADBEEFu, 0x88u, 0x100u };
    OK(gcn_cp_diagnosticar(&sd, m, sizeof m) == GCN_DIAG_SEM_DADOS && strstr(m, "no le llega nada"), "foto sin datos: %s", m);
    gcn_cp_foto_t pp = sd;
    pp.csf_stat = 0; pp.roq_avail = 0x80u; pp.roq_rb = 0x00800000u;
    OK(gcn_cp_diagnosticar(&pp, m, sizeof m) == GCN_DIAG_PFP_PARADO && strstr(m, "el PFP no lo toma"), "foto PFP parado: %s", m);
    gcn_cp_foto_t pc = sd;
    pc.h_pfp = GCN_PM4(GCN_PM4_CLEAR_STATE, 0);
    OK(gcn_cp_diagnosticar(&pc, m, sizeof m) == GCN_DIAG_PACOTE && strstr(m, "CLEAR_STATE"), "foto en un paquete: %s", m);
    gcn_cp_foto_t vz = { 0 };
    vz.rptr = vz.wptr = 0x100u;
    OK(gcn_cp_diagnosticar(&vz, m, sizeof m) == GCN_DIAG_VAZIO, "foto vacía: %s", m);
    OK(gcn_cp_diagnosticar(&sd, m, 16) == GCN_DIAG_SEM_DADOS && strlen(m) < 16, "conclusión recortada al búfer");
    OK(GCN_mmCP_CSF_STAT == 0x21B4u && GCN_mmCP_ROQ_AVAIL == 0x21DAu && GCN_mmTCC_CTRL == 0x2B80u && GCN_mmTCP_CHAN_STEER_LO == 0x2B03u &&
       GCN_mmHDP_ADDR_CONFIG == 0xBD2u && GCN_mmCP_MEC_CNTL == 0x208Du && GCN_mmRLC_GPM_STAT == 0xEC40u, "direcciones D629");
}

/* ---------------------------------------------------------------- 1. lógica pura */
static void puros(void)
{
    uint32_t buf[64];
    gcn_pm4_t b;
    gcn_pm4_iniciar(&b, buf, 64);
    OK(gcn_pm4_inicio_gfx(&b, 2u, 0u) && gcn_pm4_prova_scratch(&b, 0xDEADBEEFu) && !b.erro, "paquetes del arranque");
    /* gfx_v8_0_cp_gfx_start (Linux 6.6, sin la tabla vi_cs_data) + gfx_v8_0_ring_test_ring. */
    static const uint32_t esp[] = {
        0xC0004A00u, 0x20000000u,                   /* PREAMBLE_CNTL, BEGIN_CLEAR_STATE */
        0xC0012800u, 0x80000000u, 0x80000000u,      /* CONTEXT_CONTROL */
        0xC0026900u, 0xD4u, 2u, 0u,                 /* SET_CONTEXT_REG PA_SC_RASTER_CONFIG(_1) de Carrizo */
        0xC0004A00u, 0x30000000u,                   /* PREAMBLE_CNTL, END_CLEAR_STATE */
        0xC0001200u, 0u,                            /* CLEAR_STATE */
        0xC0021100u, 3u, 0x8000u, 0x8000u,          /* SET_BASE CE_PARTITION_BASE */
        0xC0017900u, 0x40u, 0xDEADBEEFu,            /* SET_UCONFIG_REG SCRATCH_REG0 */
    };
    OK(b.n == sizeof esp / 4u && !memcmp(buf, esp, sizeof esp), "arranque palabra a palabra (%u palabras)", b.n);
    char n[200];
    gcn_cp_stat_nomes(0x90008200u, n, sizeof n);
    OK(!strcmp(n, "CP ROQ_CE_RING PFP ROQ_RING"), "CP_STAT 90008200 = %s", n);
    gcn_cp_stat_nomes(0, n, sizeof n);
    OK(!strcmp(n, "nada"), "CP_STAT 0 = %s", n);
    gcn_cp_stat_nomes(0xFFFFFFFFu, n, 8);
    OK(strlen(n) < 8, "nombres recortados al búfer");
    OK(gcn_cp_reinicio_bits(0xA0003028u, 0x50000008u) == 0x000F0001u, "reinicio con los valores del 745 G3: %x",
       gcn_cp_reinicio_bits(0xA0003028u, 0x50000008u));
    OK(gcn_cp_reinicio_bits(0x3028u, 8u) == 0, "BIOS en reposo: sin reinicio");
    OK(gcn_cp_reinicio_bits(0xFFFFFFFFu, 0xFFFFFFFFu) == 0, "todo unos (sin GPU): sin reinicio");
    OK(!strcmp(gcn_pm4_nome(GCN_PM4(GCN_PM4_CLEAR_STATE, 0)), "CLEAR_STATE") && !strcmp(gcn_pm4_nome(0xFFFF1000u), "NOP") &&
       !strcmp(gcn_pm4_nome(0), "ninguna") && !strcmp(gcn_pm4_nome(0x12345678u), "?"), "nombres de los paquetes");
    /* D629, cuarta prueba: WRITE_DATA a registro (ME y PFP, gfx_v8_0_ring_emit_wreg) y COPY_DATA registro -> memoria
     * (gfx_v8_0_ring_emit_rreg), palabra a palabra; y los nombres de CP_STALLED_STAT1 del 745 G3. */
    gcn_pm4_iniciar(&b, buf, 64);
    OK(gcn_pm4_escrever_reg(&b, GCN_mmSCRATCH_REG1, 0x11u, false) && gcn_pm4_escrever_reg(&b, GCN_mmSCRATCH_REG2, 0x22u, true) &&
       gcn_pm4_copiar_reg(&b, GCN_mmSCRATCH_REG0, 0xF400900300ull) && !b.erro, "paquetes de las variantes");
    static const uint32_t esp4[] = {
        0xC0033700u, 0x00100000u, 0xC041u, 0u, 0x11u,                  /* WRITE_DATA, ME, DST_SEL 0, WR_CONFIRM */
        0xC0033700u, 0x40100000u, 0xC042u, 0u, 0x22u,                  /* WRITE_DATA, ENGINE_SEL 1 (PFP) */
        0xC0044000u, 0x00100500u, 0xC040u, 0u, 0x00900300u, 0xF4u,     /* COPY_DATA, SRC_SEL 0, DST_SEL 5, WR_CONFIRM */
    };
    OK(b.n == sizeof esp4 / 4u && !memcmp(buf, esp4, sizeof esp4), "variantes palabra a palabra (%u palabras)", b.n);
    gcn_pm4_iniciar(&b, buf, 64);
    OK(!gcn_pm4_escrever_reg(&b, 0, 1, false) && b.erro, "WRITE_DATA al registro 0: no");
    gcn_cp_parado_nomes(0xC00u, n, sizeof n);
    OK(!strcmp(n, "ME_HAS_ACTIVE_CE_BUFFER_FLAG ME_HAS_ACTIVE_DE_BUFFER_FLAG"), "CP_STALLED_STAT1 c00 = %s", n);
    gcn_cp_parado_nomes(0, n, sizeof n);
    OK(!strcmp(n, "nada"), "CP_STALLED_STAT1 0 = %s", n);
    OK(!strcmp(gcn_pm4_nome(GCN_PM4(GCN_PM4_COPY_DATA, 4)), "COPY_DATA"), "nombre de COPY_DATA");
    OK(GCN_mmRLC_SAFE_MODE == 0xEC05u && GCN_mmRLC_CAPTURAR_RELOGIO == 0xEC26u && GCN_mmRLC_RELOGIO_LSB == 0xEC24u &&
       GCN_mmSCRATCH_REG2 == 0xC042u, "direcciones de la cuarta prueba");
    /* Direcciones (gfx_8_0_d.h, gmc_8_1_d.h de Linux 6.6). */
    OK(GCN_mmRLC_CGTT_MGCG_OVERRIDE == 0xEC48u && GCN_mmCP_RB_WPTR_POLL_CNTL == 0x21C2u && GCN_mmCP_RB_WPTR_POLL_ADDR_LO == 0x3046u &&
       GCN_mmGMCON_DEBUG == 0xD5Fu && GCN_mmCP_PFP_HEADER_DUMP == 0x21A2u && GCN_mmCP_CPF_STATUS == 0x2087u, "direcciones");
}

/* ---------------------------------------------------------------- 2-4. el driver con el CP simulado */
static void driver(void)
{
    char m[160];
    gcn_gfx_ctx_t c = contexto();
    /* 2. El CP del 745 G3 con la secuencia de D625. */
    bios_745g3(1);
    bool ok = gcn_gfx_iniciar(&c, m, sizeof m);
    OK(ok && condicoes_ok && !colgado && gcn_gfx_ativo(), "745 G3: el anillo arranca con los relojes y el RLC antes del CP: %s", ok ? "" : m);
    OK(strstr(registro, "prueba 0a (sin el arranque), SET_UCONFIG_REG a SCRATCH_REG0 (gfx_v8_0_ring_test_ring): bien") &&
       strstr(registro, "prueba 0 (sin el arranque): llegan UCONFIG WRITE_DATA-registro-ME WRITE_DATA-registro-PFP WRITE_DATA-memoria "
                        "valla-EOP COPY_DATA; no llegan ninguna") &&
       strstr(registro, "prueba 1: arranque del GFX (PREAMBLE_CNTL") && strstr(registro, ": terminado en") &&
       strstr(registro, "prueba 1f (tras el arranque del GFX), COPY_DATA de SCRATCH_REG0 a la memoria (lo que el CP lee ahi): bien") &&
       strstr(registro, "prueba 1b (tras el arranque del GFX), WRITE_DATA del ME a SCRATCH_REG1: bien") &&
       strstr(registro, "variantes que no llegaron en alguna prueba: ninguna") &&
       strstr(registro, "RLC reiniciado, cargado y en marcha antes que el CP"), "745 G3: las líneas del registro");
    OK(regs[GCN_mmSCRATCH_REG1] == 0x5A600101u && regs[GCN_mmSCRATCH_REG2] == 0x5A600102u && zona[CTRL_DW + 64u] == 0x5A600103u,
       "745 G3: WRITE_DATA a SCRATCH_REG1/2 y a la memoria con sus valores (%x %x %x)", regs[GCN_mmSCRATCH_REG1], regs[GCN_mmSCRATCH_REG2],
       zona[CTRL_DW + 64u]);
    OK(strstr(registro, "RLC por dentro (cargado por registros): reloj de la GPU") && strstr(registro, "avanza: el RLC tiene reloj") &&
       strstr(registro, "modo seguro: contesta (su microcodigo CORRE)") && strstr(registro, ", salida bien") && modos_seguros == 1 &&
       regs[GCN_mmRLC_SAFE_MODE] == 0, "745 G3: las preguntas al RLC (reloj y modo seguro, entrada y salida)");
    OK(regs[GCN_mmRLC_CGCG_CGLS_CTRL] == (0x0733E891u & ~3u) && regs[GCN_mmRLC_PG_CNTL] == 0 &&
       regs[GCN_mmCP_RB_WPTR_POLL_CNTL] == GCN_WPTR_POLL_CNTL_CZ, "745 G3: CGCG/CGLS fuera, PG 0 y POLL_CNTL de cz_mgcg_cgcg_init");
    OK(!wptr_distintos, "la copia del puntero de escritura en memoria sigue al registro (%u veces distinta)", wptr_distintos);
    /* D629: con el anillo en marcha, los de oro puestos, el MEC parado, GMCON_DEBUG sin GFX_STALL y GB_ADDR_CONFIG = HDP. */
    OK(ouro_ok(), "745 G3: TCC/TCP, MEC, GMCON y GB_ADDR_CONFIG como Linux");
    OK(strstr(registro, "registros de oro de Carrizo") && strstr(registro, "memoria del GFX (antes (BIOS))") &&
       strstr(registro, "microcodigo leido de vuelta") && strstr(registro, "CP soltado y sin paquetes (1 ms): CP_STAT 0 (nada)") &&
       strstr(registro, "GMCON_DEBUG 101 -> 100") && strstr(registro, "MEC parado"), "745 G3: las líneas de D629");
    OK(com_rlc_vezes == 1 && com_rlc_rlc_ligado, "745 G3: la medida con el RLC se llama una vez, con el RLC en marcha y el CP parado");
    gcn_gfx_parar("prueba");
    OK(!gcn_gfx_ativo() && !como_bios("745 G3 tras parar"), "745 G3: al parar, todo como lo dejó la BIOS");
    /* 2b. Lo de antes de D625 (CP antes que el RLC, con CGCG y PG de la BIOS) se cuelga en este modelo: se comprueba
     * que el modelo lo distingue. */
    bios_745g3(1);
    regs[GCN_mmCP_RB0_WPTR] = 0x100u;
    regs[GCN_mmCP_RB0_BASE] = (uint32_t)(MC_ZONA >> 8); regs[GCN_mmCP_RB0_BASE_HI] = (uint32_t)(MC_ZONA >> 40);
    regs[GCN_mmCP_ME_CNTL] = 0;
    cp_passo();
    OK(colgado && regs[GCN_mmCP_STAT] == 0x90008200u, "modelo: con el RLC parado y CGCG/PG de la BIOS el CP se cuelga como en el 745 G3");
    /* 2c (D629). La segunda prueba del 745 G3: no le llega el anillo; y otro en el que llega y el PFP no lo toma. Las
     * dos fallan con plazo, la conclusión lo dice y todo vuelve a la BIOS. */
    bios_745g3(3);
    ok = gcn_gfx_iniciar(&c, m, sizeof m);
    OK(!ok && strstr(registro, "conclusion (prueba 0): el CP pidio el anillo a la memoria y no le llega nada") &&
       strstr(registro, "CSF_STAT 1104 (17 lecturas pedidas"), "sin datos: la conclusión lo dice");
    OK(!como_bios("sin datos tras soltar") && reinicios == 1, "sin datos: reinicio y todo como estaba");
    bios_745g3(4);
    ok = gcn_gfx_iniciar(&c, m, sizeof m);
    OK(!ok && strstr(registro, "conclusion (prueba 0): el anillo esta en la cola del PFP y el PFP no lo toma") &&
       strstr(registro, "(128 palabras del anillo en la cola del PFP)"), "PFP parado: la conclusión lo dice");
    OK(!como_bios("PFP parado tras soltar"), "PFP parado: todo como estaba");
    /* 2d (D629, tercera prueba). El PFP solo arranca con el microcódigo cargado por el SMU y el GFX encendido. */
    gcn_gfx_ctx_t cs = contexto_smu();
    bios_745g3(5);
    ok = gcn_gfx_iniciar(&cs, m, sizeof m);
    OK(ok && smu_cargas == 1 && smu_carregou && smu_mantido && smu_mascara == 0x11Cu && gcn_gfx_ativo() && reinicios == 1,
       "carga por el SMU: el anillo arranca a la segunda (%s; %d cargas, mascara %x, %u reinicios)", ok ? "" : m, smu_cargas, smu_mascara,
       reinicios);
    {
        const char *f0 = strstr(registro, "prueba 0a ("), *b0 = f0 ? strstr(f0 + 1, "prueba 0a (") : NULL;
        OK(f0 && b0 && strstr(f0, "FALLO") < b0 && strstr(b0, "bien") && strstr(registro, "microcodigo cargado por el SMU") &&
           strstr(registro, "el CP estaba colgado tras la prueba con lo cargado por registros"),
           "carga por el SMU: prueba 0 falla con lo cargado por registros y pasa con lo del SMU");
    }
    OK(strstr(registro, "energia del GFX (tras pedirselo al SMU): VDDGFX 1000 mV") && strstr(registro, "carga por el SMU: tabla de 4 tareas") &&
       strstr(registro, "RLC reiniciado y en marcha otra vez (cargado por el SMU): bien") &&
       strstr(registro, "microcodigo leido de vuelta (cargado por el SMU)") &&
       strstr(registro, "NO SIRVE: UCODE_DATA devuelve la ultima palabra escrita") && strstr(registro, "RLC cargado por registros: RLC_STAT"),
       "carga por el SMU: las líneas del registro");
    OK(regs[GCN_mmRLC_CNTL] & GCN_RLC_F32, "carga por el SMU: el RLC en marcha");
    gcn_gfx_parar("prueba");
    OK(smu_soltos == 1 && !smu_mantido && !como_bios("carga por el SMU tras parar"), "carga por el SMU: al parar, el SMU y todo como estaba");
    bios_745g3(5);
    smu_falha = true;
    ok = gcn_gfx_iniciar(&cs, m, sizeof m);
    OK(!ok && smu_cargas == 1 && smu_soltos == 1 && strstr(registro, "la carga por el SMU no salio") &&
       strstr(registro, "RLC reiniciado y en marcha otra vez (cargado por registros): bien") && !como_bios("carga por el SMU fallida") &&
       strstr(registro, "microcodigo otra vez por registros"),
       "carga por el SMU que falla: sigue por registros, la prueba falla y todo vuelve (%s)", m);
    /* 2e (D629, cuarta prueba). Lo del 745 G3 con lo del SMU: el CP consume SET_UCONFIG_REG y no lo escribe. Falla sin
     * colgarse, dice qué llega y todo vuelve; el RLC que no contesta al modo seguro deja RLC_SAFE_MODE a 0. */
    bios_745g3(6);
    rlc_mudo = true;
    ok = gcn_gfx_iniciar(&cs, m, sizeof m);
    OK(!ok && reinicios == 1 && strstr(m, "no llegan: UCONFIG") && !gcn_gfx_ativo(), "UCONFIG perdido: falla sin colgarse (%s, %u reinicios)",
       m, reinicios);
    OK(strstr(registro, "SCRATCH_REG0 (gfx_v8_0_ring_test_ring): FALLO") && strstr(registro, ": el CP lo consumio y no llego") &&
       strstr(registro, "prueba 0 (sin el arranque): llegan WRITE_DATA-registro-ME WRITE_DATA-registro-PFP WRITE_DATA-memoria valla-EOP "
                        "COPY_DATA; no llegan UCONFIG") &&
       strstr(registro, "prueba 1 (tras el arranque del GFX): llegan WRITE_DATA-registro-ME") && strstr(registro, "CP_STALLED_STAT1 0 (nada); MEQ_STAT"),
       "UCONFIG perdido: las líneas dicen qué llega en las dos pruebas");
    OK(strstr(registro, "modo seguro: NO CONTESTA (su microcodigo no corre)") && modos_seguros == 0 && regs[GCN_mmRLC_SAFE_MODE] == 0 &&
       !como_bios("UCONFIG perdido tras soltar") && smu_soltos == 1, "UCONFIG perdido: el RLC mudo y todo como estaba");
    /* 2f. SET_UCONFIG_REG solo llega tras el arranque del GFX: la prueba 0 lo dice y el anillo arranca con la 1. */
    bios_745g3(7);
    ok = gcn_gfx_iniciar(&cs, m, sizeof m);
    OK(ok && gcn_gfx_ativo() && strstr(registro, "0a (sin el arranque), SET_UCONFIG_REG a SCRATCH_REG0 (gfx_v8_0_ring_test_ring): FALLO") &&
       strstr(registro, "1a (tras el arranque del GFX), SET_UCONFIG_REG a SCRATCH_REG0 (gfx_v8_0_ring_test_ring): bien") &&
       strstr(registro, "variantes que no llegaron en alguna prueba: UCONFIG"), "UCONFIG tras el arranque: el anillo arranca (%s)", ok ? "" : m);
    gcn_gfx_parar("prueba");
    OK(!como_bios("UCONFIG tras el arranque, tras parar"), "UCONFIG tras el arranque: al parar, todo como estaba");
    OK(GCN_GFX_SMU_UCODE + 3u * 4096u + 5u * 4096u * 2u + 3u * 4096u <= GCN_GFX_BYTES, "las imagenes caben en la zona");
    /* 3. Un CP que se cuelga siempre: falla con plazo, se reinicia y todo vuelve. */
    bios_745g3(2);
    ok = gcn_gfx_iniciar(&c, m, sizeof m);
    OK(!ok && strstr(m, "no ejecuta el anillo") && !gcn_gfx_ativo(), "colgado: falla en la prueba 0: %s", m);
    OK(reinicios == 1 && !colgado && regs[GCN_mmCP_STAT] == 0, "colgado: el CP se reinicia al soltarlo (%u reinicios)", reinicios);
    OK(strstr(registro, "CP por dentro (prueba 0)") && strstr(registro, "PFP c0001200 (CLEAR_STATE)"),
       "colgado: el diagnóstico dice el paquete del PFP");
    OK(strstr(registro, "el CP estaba colgado al soltarlo"), "colgado: el reinicio sale en el registro");
    OK(!como_bios("colgado tras soltar"), "colgado: todo como lo dejó la BIOS");
    /* 3b. Ya colgado de antes (otro intento en este arranque): se reinicia antes de cargar. */
    bios_745g3(1);
    colgar();
    ok = gcn_gfx_iniciar(&c, m, sizeof m);
    OK(ok && reinicios == 1 && strstr(registro, "colgado antes de cargarlo"), "ya colgado: reinicio antes de cargar y el anillo arranca: %s", m);
    gcn_gfx_parar("prueba");
    /* 3c. GPU que lee todo unos: no se toca nada. */
    bios_745g3(1);
    memset(regs, 0xFF, sizeof regs);
    sem_gpu = true;
    uint32_t antes = regs[GCN_mmRLC_CGCG_CGLS_CTRL];
    OK(!gcn_gfx_iniciar(&c, m, sizeof m) && regs[GCN_mmRLC_CGCG_CGLS_CTRL] == antes && regs[GCN_mmGRBM_SOFT_RESET] == 0xFFFFFFFFu,
       "todo unos: no se escribe nada (%s)", m);
    sem_gpu = false;
}

/* ---------------------------------------------------------------- D634: el primer triángulo */
static uint32_t conta_linhas(const char *que)
{
    uint32_t n = 0;
    for (const char *p = registro; (p = strstr(p, que)); p++) n++;
    return n;
}

static void triangulo(void)
{
    /* Los sombreadores, palabra a palabra (lo documentado en gcn_isa.c). */
    static const uint32_t vs_esp[] = { 0x26020081u, 0x26040082u, 0x7E020D01u, 0x7E040D02u, 0x02020301u, 0x020202F3u, 0x020404F3u,
                                       0x7E060280u, 0x7E0802F2u, 0xC40008CFu, 0x04030201u, 0xC400020Fu, 0x04030303u, 0xBF810000u };
    static const uint32_t ps_esp[] = { 0x7E000200u, 0x7E020201u, 0x7E040202u, 0x7E060203u, 0xD2960000u, 0x00020300u, 0xD2960001u,
                                       0x00020702u, 0xC4001C0Fu, 0x00000100u, 0xBF810000u };   /* ps_const_shader_gfx9 de libdrm */
    uint32_t vs[32], ps[32], nvs = gcn_isa_vs_id(vs, 32), nps = gcn_isa_ps_plano(ps, 32);
    OK(nvs == 14 && !memcmp(vs, vs_esp, sizeof vs_esp) && nps == 11 && !memcmp(ps, ps_esp, sizeof ps_esp), "sombreadores del triangulo, palabra a palabra");
    OK(gcn_isa_vs_id(vs, 13) == 0 && gcn_isa_ps_plano(ps, 10) == 0, "sombreadores: sin sitio, 0");
    /* El VS en el intérprete: los tres vértices. */
    static const float xy[3][2] = { { -1, -1 }, { 1, -1 }, { -1, 1 } };
    for (uint32_t i = 0; i < 3; i++) {
        onda_t o;
        memset(&o, 0, sizeof o);
        o.v[0] = i;
        OK(correr(vs_esp, &o) && o.tem_pos && de_bits(o.pos[0]) == xy[i][0] && de_bits(o.pos[1]) == xy[i][1] && de_bits(o.pos[2]) == 0.0f &&
           de_bits(o.pos[3]) == 1.0f, "VS: vertice %u en (%g, %g)", i, de_bits(o.pos[0]), de_bits(o.pos[1]));
    }
    /* La tabla: sin repetidos, cada registro en su rango, direcciones alineadas. */
    gcn_tri_end_t e = { MC_ZONA + GCN_TRI_OFF_VS, MC_ZONA + GCN_TRI_OFF_PS, MC_ZONA + GCN_TRI_OFF_ALVO }, ruim = e;
    static gcn_tri_reg_t t[GCN_TRI_REGS_MAX];
    uint32_t nt = gcn_tri_tabela(&e, t, GCN_TRI_REGS_MAX), rep = 0, fora = 0;
    for (uint32_t i = 0; i < nt; i++) {
        bool ctx = t[i].reg >= GCN_REG_CONTEXTO_INI && t[i].reg < GCN_REG_CONTEXTO_FIM, sh = t[i].reg >= GCN_REG_SH_INI && t[i].reg < GCN_REG_SH_FIM;
        if (!ctx && !sh) fora++;
        if (!t[i].nome || !t[i].nome[0]) fora++;
        for (uint32_t j = 0; j < i; j++) if (t[j].reg == t[i].reg) rep++;
    }
    uint32_t zb[1024];
    gcn_pm4_t z;
    gcn_pm4_iniciar(&z, zb, 1024);
    OK(gcn_tri_zerar(&z) && z.n == GCN_TRI_ZEROS_DW && zb[0] == GCN_PM4(GCN_PM4_SET_CONTEXT_REG, 60) && zb[1] == 0 && zb[2] == 0,
       "contexto a cero: %u palabras", z.n);
    { uint32_t cob = 0, raster = 0;
      for (uint32_t i = 0; i < z.n; ) {
          uint32_t n = ((zb[i] >> 16) & 0x3FFFu), ini = zb[i + 1];
          if (n > 60u) cob += 10000;
          for (uint32_t k2 = 0; k2 < n; k2++) { if (ini + k2 == 0xD4u || ini + k2 == 0xD5u) raster++; if (zb[i + 2 + k2]) cob += 10000; }
          cob += n;
          i += 2u + n;
      }
      OK(cob == 885 && !raster, "contexto a cero: 885 registros en paquetes de 60 como mucho, sin PA_SC_RASTER_CONFIG (%u, %u)", cob, raster); }
    gcn_pm4_iniciar(&z, zb, GCN_TRI_ZEROS_DW - 1u);
    OK(!gcn_tri_zerar(&z) && z.n == 0, "contexto a cero sin sitio: nada");
    OK(nt > 100 && nt <= GCN_TRI_REGS_MAX && !rep && !fora, "tabla del estado: %u registros, %u repetidos, %u fuera de rango", nt, rep, fora);
    ruim.alvo_mc += 4;
    OK(gcn_tri_tabela(&ruim, t, GCN_TRI_REGS_MAX) == 0 && gcn_tri_tabela(&e, t, 16) == 0, "tabla: direccion sin alinear o sin sitio, 0");
    OK(GCN_TRI_OFF_VS >= GCN_GFX_LIVRE && GCN_TRI_OFF_PS >= GCN_TRI_OFF_VS + GCN_TRI_SOMBRA_BYTES &&
       GCN_TRI_OFF_ALVO >= GCN_TRI_OFF_PS + GCN_TRI_SOMBRA_BYTES && GCN_TRI_OFF_ALVO + GCN_TRI_PIXELS * 4u <= GCN_GFX_SMU_TOC,
       "el triangulo cabe en la zona libre del GFX");
    uint32_t buf[512];
    gcn_pm4_t b;
    gcn_pm4_iniciar(&b, buf, 512);
    OK(gcn_tri_estado(&b, &e) && b.n == 3u + 3u * nt && buf[0] == GCN_PM4(GCN_PM4_CONTEXT_CONTROL, 1), "paquetes del estado: %u palabras", b.n);
    uint32_t com_idx = 0;
    for (uint32_t i = 3; i < b.n; i += 3) {
        if (buf[i + 1] == (0x10000000u | 0x2AAu) && buf[i + 2] == 0x2010007Fu) com_idx++;   /* IA_MULTI_VGT_PARAM, índice 1 */
        else if (buf[i + 1] == (0x20000000u | 0x2D6u)) com_idx++;                            /* VGT_LS_HS_CONFIG, índice 2 */
        else if (buf[i + 1] >> 28) com_idx += 100;
    }
    OK(com_idx == 2, "estado: IA_MULTI_VGT_PARAM con indice 1 y VGT_LS_HS_CONFIG con 2, y ninguno mas (%u)", com_idx);
    gcn_pm4_iniciar(&b, buf, 16);
    OK(gcn_tri_desenho(&b, 0) && b.n == 10 && buf[0] == GCN_PM4(GCN_PM4_SET_UCONFIG_REG, 1) && buf[1] == 0x10000242u && buf[2] == 4u &&
       buf[7] == GCN_PM4(GCN_PM4_DRAW_INDEX_AUTO, 1) && buf[8] == 3u && buf[9] == 2u, "paquetes del dibujo (VGT_PRIMITIVE_TYPE con indice 1, como libdrm)");
    gcn_pm4_iniciar(&b, buf, 32);
    OK(gcn_tri_desenho(&b, 0x1000) && b.n == 20 && buf[3] == GCN_PM4(GCN_PM4_EVENT_WRITE, 0) && buf[4] == 0x19u &&
       buf[5] == GCN_PM4(GCN_PM4_EVENT_WRITE, 2) && buf[6] == 0x21Eu && buf[7] == 0x1000u && buf[8] == 0 && buf[16] == buf[5] &&
       buf[18] == 0x1000u + GCN_TRI_ESTAT_BYTES, "paquetes del dibujo con los contadores de la tuberia");
    gcn_pm4_iniciar(&b, buf, 16);
    OK(!gcn_tri_desenho(&b, 0x1004) && b.erro, "contadores en una direccion sin alinear a 8: nada");
    gcn_pm4_iniciar(&b, buf, 8);
    OK(gcn_pm4_reg_idx(&b, GCN_mmSCRATCH_REG0, 3, 7) && buf[1] == 0x30000040u && !gcn_pm4_reg_idx(&b, GCN_mmSCRATCH_REG0, 16, 7), "SET_*_REG con indice");
    gcn_pm4_iniciar(&b, buf, 16);
    OK(gcn_pm4_sincronizar_cb(&b) && b.n == 7 && buf[0] == GCN_PM4(GCN_PM4_EVENT_WRITE, 0) && buf[1] == 0x31u &&
       buf[2] == 0xC0034300u && buf[3] == 0x02000040u && buf[4] == 0xFFFFFFFFu && buf[5] == 0 && buf[6] == 0xAu, "SURFACE_SYNC del CB 0");
    gcn_pm4_iniciar(&b, buf, 6);
    OK(!gcn_pm4_sincronizar_cb(&b) && b.erro && b.n == 0, "SURFACE_SYNC sin sitio: nada escrito");
    /* La comprobación con imágenes hechas a mano. */
    static uint32_t px[GCN_TRI_PIXELS];
    gcn_tri_res_t r;
    for (uint32_t i = 0; i < GCN_TRI_PIXELS; i++) px[i] = GCN_TRI_FUNDO;
    gcn_tri_avaliar(px, &r);
    OK(!r.bem && r.cor == 0 && r.fundo == GCN_TRI_PIXELS && r.erros == 2016, "destino intacto: %u errores", r.erros);
    for (uint32_t y = 0; y < 64; y++) for (uint32_t x = 0; x < 64; x++) px[y * 64 + x] = x + y < 63 ? 0xFF3F7FFEu : GCN_TRI_FUNDO;
    gcn_tri_avaliar(px, &r);
    OK(r.bem && r.cor == 2016 && r.outros == 0 && r.espelho == 0, "triangulo exacto (color con tolerancia): bien");
    for (uint32_t i = 0; i < 64; i++) px[i * 64 + 63 - i] = GCN_TRI_COR;   /* la diagonal también vale */
    gcn_tri_avaliar(px, &r);
    OK(r.bem && r.cor == 2080, "con la diagonal: bien");
    char l[33];
    gcn_tri_linha(px, 0, l);
    OK(!strcmp(l, "################################"), "mapa, fila 0: %s", l);
    gcn_tri_linha(px, 8, l);
    OK(!strcmp(l, "################................"), "mapa, fila 8: %s", l);
    px[40 * 64 + 40] = GCN_TRI_COR;
    gcn_tri_avaliar(px, &r);
    OK(!r.bem && r.erros == 1, "un pixel de mas fuera: mal");
    px[40 * 64 + 40] = 0xFFFF8040u;
    gcn_tri_avaliar(px, &r);
    OK(!r.bem && r.outros == 1 && r.outro_x == 40 && r.outro_y == 40 && r.outro_valor == 0xFFFF8040u, "un pixel de otro color: mal y dice cual");
    for (uint32_t y = 0; y < 64; y++) for (uint32_t x = 0; x < 64; x++) px[y * 64 + x] = x + (63 - y) < 63 ? GCN_TRI_COR : GCN_TRI_FUNDO;
    gcn_tri_avaliar(px, &r);
    OK(!r.bem && r.espelho == 2, "reflejado en y: mal y lo dice (%u)", r.espelho);

    /* El driver con la GPU de software. */
    char m[160];
    gcn_gfx_ctx_t c = contexto();
    /* 1. Sale: la BIOS con PA_SC_FIFO_SIZE a 0 (se pone el de Linux) y la tabla de mosaicos vacía. */
    bios_745g3(1);
    OK(!gcn_gfx_triangulo(m, sizeof m) && strstr(m, "no esta en marcha"), "triangulo sin el anillo: no hace nada (%s)", m);
    bool ok = gcn_gfx_iniciar(&c, m, sizeof m) && gcn_gfx_triangulo(m, sizeof m);
    OK(ok && gcn_gfx_ativo() && gpu_desenhos == 1 && gpu_ondas_ruins == 0 && gpu_sincronias == 0, "triangulo: sale (%s; %u dibujos, %u ondas malas)",
       ok ? "" : m, gpu_desenhos, gpu_ondas_ruins);
    OK(strstr(registro, "triangulo: BIEN: 2016 pixeles del color ff4080ff dentro y 2080 de fondo fuera") &&
       strstr(registro, "de sombreadores 15 de 15, de contexto 106 de 106") && strstr(registro, "A, el estado") &&
       strstr(registro, "segun el CP: CB_COLOR0_BASE f4009080 (mandado f4009080), CB_COLOR0_INFO 28028 (mandado 28028)") &&
       strstr(registro, "tuberia (contadores despues menos antes): IA 3 vertices y 1 primitivas, VS 3, recorte entran 1 y salen 1, PS 2016 pixeles") && strstr(registro, "terminado") &&
       strstr(registro, "PA_SC_FIFO_SIZE 0 -> 98184020 (estaba a 0: el de Linux)") && strstr(registro, "GB_TILE_MODE8 0 -> 4") &&
       strstr(registro, "gcn:   ################................\n") && conta_linhas("[GPU3D] gcn:   ##") == 16, "triangulo: las lineas del registro");
    OK(zona[GCN_TRI_OFF_ALVO / 4u] == GCN_TRI_COR && zona[GCN_TRI_OFF_ALVO / 4u + GCN_TRI_PIXELS - 1u] == GCN_TRI_FUNDO &&
       zona[GCN_TRI_OFF_VS / 4u] == vs_esp[0] && zona[GCN_TRI_OFF_PS / 4u] == ps_esp[0] && zona[GCN_TRI_OFF_VS / 4u + 14u] == 0,
       "triangulo: la memoria (destino y sombreadores)");
    OK(regs[GCN_mmGB_TILE_MODE8] == GCN_TILE_LINEAR_ALINHADO && regs[GCN_mmPA_SC_FIFO_SIZE] == GCN_FIFO_SIZE_LINUX, "triangulo: configuracion puesta");
    gcn_gfx_parar("prueba");
    OK(!como_bios("triangulo, tras parar"), "triangulo: al parar, todo como estaba (tambien GB_TILE_MODE8 y PA_SC_FIFO_SIZE)");
    /* 1b. Una BIOS con PA_SC_FIFO_SIZE puesto: no se toca. */
    bios_745g3(1);
    regs[GCN_mmPA_SC_FIFO_SIZE] = 0x12345u; bios[sizeof lista / sizeof lista[0] - 1u] = 0x12345u;
    ok = gcn_gfx_iniciar(&c, m, sizeof m) && gcn_gfx_triangulo(m, sizeof m);
    OK(ok && regs[GCN_mmPA_SC_FIFO_SIZE] == 0x12345u && strstr(registro, "(el de la BIOS, sin tocar)"), "triangulo: PA_SC_FIFO_SIZE de la BIOS sin tocar");
    gcn_gfx_parar("prueba");
    OK(!como_bios("triangulo 1b, tras parar"), "triangulo 1b: al parar, todo como estaba");
    /* 2. El dibujo cuelga el CP: falla con plazo, el anillo se para, el CP se reinicia y todo vuelve. */
    bios_745g3(1);
    ok = gcn_gfx_iniciar(&c, m, sizeof m);
    gpu_modo = 1;
    OK(ok && !gcn_gfx_triangulo(m, sizeof m) && strstr(m, "no termina el dibujo") && !gcn_gfx_ativo() && reinicios == 1 && !colgado,
       "dibujo colgado: falla, anillo parado y CP reiniciado (%s; %u reinicios)", m, reinicios);
    OK(strstr(registro, "B, el dibujo (DRAW_INDEX_AUTO de 3 vertices) (20 palabras y la valla): NO TERMINA") &&
       strstr(registro, "CP por dentro (triangulo B)") && strstr(registro, "leido con el dibujo sin terminar: 0 pixeles del color, 4096 de fondo") &&
       !como_bios("dibujo colgado"), "dibujo colgado: el diagnostico y todo como estaba");
    /* 3. La GPU lo consume y no escribe nada: falla sin colgarse, tras probar SURFACE_SYNC; el anillo sigue. */
    bios_745g3(1);
    ok = gcn_gfx_iniciar(&c, m, sizeof m);
    gpu_modo = 2;
    OK(ok && !gcn_gfx_triangulo(m, sizeof m) && strstr(m, "el destino sigue intacto") && gcn_gfx_ativo() && gpu_sincronias == 1 &&
       strstr(registro, "leido tras SURFACE_SYNC: 0 pixeles del color") && strstr(registro, "triangulo: FALLO") &&
       strstr(registro, "gcn:   ................................\n") && strstr(registro, "IA 3 vertices y 1 primitivas, VS 0, ") &&
       strstr(registro, "hay vertices pero el VS no corrio"), "sin pixeles: falla, lo dice y el anillo sigue (%s)", m);
    gcn_gfx_parar("prueba");
    OK(!como_bios("sin pixeles, tras parar"), "sin pixeles: al parar, todo como estaba");
    OK(conta_linhas("triangulo, variante ") == 18 && strstr(registro, "variantes que dan pixeles (bits): 0 de 9 probadas"),
       "sin pixeles: se prueban las 9 variantes y ninguna da nada (%u lineas)", conta_linhas("triangulo, variante "));
    /* 3b. Como en el 745 G3 (pasa el recorte y no cubre nada), en una GPU a la que sí le vale la lista de rectángulos: el
     * triángulo falla, y la variante 1 dice que salen píxeles. */
    bios_745g3(1);
    ok = gcn_gfx_iniciar(&c, m, sizeof m);
    gpu_modo = 6;
    OK(ok && !gcn_gfx_triangulo(m, sizeof m) && gcn_gfx_ativo() && strstr(registro, "recorte entran 1 y salen 1, PS 0 pixeles: el triangulo paso el recorte") &&
       strstr(registro, "variante 1 (lista de rectangulos (como las pruebas de libdrm): el cuadrado entero): PS 2016") &&
       strstr(registro, "SALEN PIXELES") && strstr(registro, "variantes que dan pixeles (bits): 1 de 9 probadas"), "variantes: la de rectangulos da pixeles (%s)", m);
    gcn_gfx_parar("prueba");
    OK(!como_bios("variantes, tras parar"), "variantes: al parar, todo como estaba");
    /* 4. Los píxeles solo llegan con SURFACE_SYNC: sale, y el registro dice que hizo falta. */
    bios_745g3(1);
    ok = gcn_gfx_iniciar(&c, m, sizeof m);
    gpu_modo = 3;
    OK(ok && gcn_gfx_triangulo(m, sizeof m) && gpu_sincronias == 1 && strstr(registro, "leido tras la valla: 0 pixeles del color") &&
       strstr(registro, "leido tras SURFACE_SYNC: 2016 pixeles del color") && strstr(registro, "triangulo: BIEN"), "solo con SURFACE_SYNC: sale");
    gcn_gfx_parar("prueba");
    /* 5. Reflejado en y, y otro color: fallan y lo dicen. */
    bios_745g3(1);
    ok = gcn_gfx_iniciar(&c, m, sizeof m);
    gpu_modo = 4;
    OK(ok && !gcn_gfx_triangulo(m, sizeof m) && strstr(registro, "pero REFLEJADO en y") && strstr(m, "no sale donde debe"), "reflejado: %s", m);
    gcn_gfx_parar("prueba");
    bios_745g3(1);
    ok = gcn_gfx_iniciar(&c, m, sizeof m);
    gpu_modo = 5;
    OK(ok && !gcn_gfx_triangulo(m, sizeof m) && strstr(m, "escribe pero no el color esperado") && strstr(registro, "otros (el primero ff8040ff en 0,0)"),
       "otro color: %s", m);
    gcn_gfx_parar("prueba");
    OK(!como_bios("otro color, tras parar"), "otro color: al parar, todo como estaba");
}

/* D637: el «clock gating» y la carga de prueba en el driver de verdad, con la GPU de software. */
static void energia(void)
{
    char m[160];
    uint32_t d = 0, e = 0;
    gcn_gfx_ctx_t c = contexto();
    /* 1. Sin el anillo: nada. */
    bios_745g3(1);
    OK(!gcn_gfx_cg(true, m, sizeof m) && strstr(m, "no esta en marcha") && !gcn_gfx_carga(5, &d, &e), "energia sin el anillo: nada (%s)", m);
    /* 2. Con el anillo y sin el triángulo: la carga no corre. Con él: relojes, carga y vuelta. */
    bool ok = gcn_gfx_iniciar(&c, m, sizeof m);
    OK(ok && !gcn_gfx_carga_pronta() && !gcn_gfx_carga(5, &d, &e) && d == 0, "carga sin el triangulo: no");
    ok = ok && gcn_gfx_triangulo(m, sizeof m);
    uint32_t cgts0 = regs[GCN_mmCGTS_SM_CTRL_REG], slp0 = regs[GCN_mmRLC_MEM_SLP_CNTL], mgcg0 = regs[GCN_mmRLC_CGTT_MGCG_OVERRIDE];
    uint32_t cgcg0 = regs[GCN_mmRLC_CGCG_CGLS_CTRL], int0 = regs[GCN_mmCP_INT_CNTL_RING0], des0 = gpu_desenhos;
    OK(ok && !(gcn_gfx_cg_estado() & (GCN_CG_MGCG | GCN_CG_CGCG | GCN_CG_CGLS)) && mgcg0 == 0xFFFFFFFFu && !(cgcg0 & 3u), "antes: relojes forzados, como los deja el arranque del anillo");
    OK(ok && gcn_gfx_cg(true, m, sizeof m) && gcn_gfx_cg_ligado(), "«clock gating»: se enciende (%s)", m);
    OK(regs[GCN_mmRLC_CGCG_CGLS_CTRL] == 0x0020003Fu && regs[GCN_mmCGTS_SM_CTRL_REG] == 0x96940200u &&
       regs[GCN_mmRLC_CGTT_MGCG_OVERRIDE] == 0xFFFFFFE0u && (regs[GCN_mmRLC_MEM_SLP_CNTL] & 1u) && (regs[GCN_mmCP_MEM_SLP_CNTL] & 1u) &&
       regs[GCN_mmCP_INT_CNTL_RING0] == GCN_CP_INT_REPOSO && regs[GCN_mmRLC_SAFE_MODE] == 0 && regs[GCN_mmGRBM_GFX_INDEX] == 0xE0000000u,
       "«clock gating»: los registros de Linux (CGCG %x, CGTS %x, MGCG %x)", regs[GCN_mmRLC_CGCG_CGLS_CTRL], regs[GCN_mmCGTS_SM_CTRL_REG],
       regs[GCN_mmRLC_CGTT_MGCG_OVERRIDE]);
    OK(strstr(registro, "«clock gating» del GFX ENCENDER: bien") && strstr(registro, "ahora MGCG CGCG CGLS CGTS CGTS-LS RLC-LS CP-LS") &&
       strstr(registro, "(0 agotadas)") && strstr(registro, "con los avisos de reposo del CP") &&
       strstr(registro, "el anillo sigue vivo con los relojes nuevos"), "«clock gating»: las lineas del registro");
    OK(gcn_gfx_carga_pronta() && gcn_gfx_carga(5, &d, &e) && e >= 1 && d >= 80u * e && gpu_desenhos == des0 + d && gpu_ondas_ruins == 0,
       "carga: %u dibujos en %u entregas (la GPU hizo %u) y el triangulo sigue", d, e, gpu_desenhos - des0);
    OK(gcn_gfx_cg(false, m, sizeof m) && !gcn_gfx_cg_ligado() && regs[GCN_mmRLC_CGCG_CGLS_CTRL] == cgcg0 && regs[GCN_mmCGTS_SM_CTRL_REG] == cgts0 &&
       regs[GCN_mmRLC_CGTT_MGCG_OVERRIDE] == mgcg0 && regs[GCN_mmRLC_MEM_SLP_CNTL] == slp0 && regs[GCN_mmCP_INT_CNTL_RING0] == int0,
       "«clock gating»: se apaga y los registros vuelven (%s)", m);
    /* Encendido otra vez y el anillo parado: se apaga solo antes de parar el CP y todo queda como la BIOS. */
    OK(gcn_gfx_cg(true, m, sizeof m), "«clock gating»: otra vez");
    gcn_gfx_parar("prueba");
    OK(strstr(registro, "«clock gating» del GFX apagado al soltar: bien") && !gcn_gfx_cg_ligado() && !gcn_gfx_carga_pronta() &&
       !como_bios("energia, tras parar") && regs[GCN_mmCGTS_SM_CTRL_REG] == cgts0 && regs[GCN_mmRLC_MEM_SLP_CNTL] == slp0,
       "al parar el anillo: el «clock gating» fuera y todo como estaba");
    /* 3. El RLC no contesta al modo seguro: no se escribe nada y el anillo sigue. */
    bios_745g3(1);
    ok = gcn_gfx_iniciar(&c, m, sizeof m) && gcn_gfx_triangulo(m, sizeof m);
    rlc_mudo = true;
    mgcg0 = regs[GCN_mmRLC_CGTT_MGCG_OVERRIDE]; cgcg0 = regs[GCN_mmRLC_CGCG_CGLS_CTRL]; cgts0 = regs[GCN_mmCGTS_SM_CTRL_REG];
    OK(ok && !gcn_gfx_cg(true, m, sizeof m) && strstr(m, "no contesta al modo seguro") && !gcn_gfx_cg_ligado() && gcn_gfx_ativo() &&
       regs[GCN_mmRLC_CGTT_MGCG_OVERRIDE] == mgcg0 && regs[GCN_mmRLC_CGCG_CGLS_CTRL] == cgcg0 && regs[GCN_mmCGTS_SM_CTRL_REG] == cgts0 &&
       regs[GCN_mmRLC_SAFE_MODE] == 0, "RLC mudo: nada escrito y el anillo sigue (%s)", m);
    OK(gcn_gfx_carga(5, &d, &e) && d > 0, "y la carga sigue saliendo sin «clock gating»");
    gcn_gfx_parar("prueba");
    OK(!como_bios("energia con el RLC mudo, tras parar"), "RLC mudo: al parar, todo como estaba");
}

int main(int argc, char **argv)
{
    snprintf(dir_fw, sizeof dir_fw, "%s", argc > 1 ? argv[1] : "firmware");
    puros();
    puros_d629();
    driver();
    triangulo();
    energia();
    if (falhas) { printf("%d fallos\n", falhas); return 1; }
    printf("arranque del GFX de Carrizo (paquetes, CP_STAT, reinicio, modelo del 745 G3, CP colgado y vuelta a la BIOS; D629: "
           "registros de oro, microcodigo leido de vuelta, conclusion del diagnostico, GFX encendido y carga por el SMU; D634: el "
           "primer triangulo con una GPU de software; D637: «clock gating» y carga de prueba): todo bien\n");
    return 0;
}
