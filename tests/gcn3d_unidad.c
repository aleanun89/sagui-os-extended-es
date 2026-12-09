// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn3d_unidad.c - prueba de unidad en el PC de la r3 de GCN (D618, h616): la GART (valores frente a los campos
 * de gmc_8_1_sh_mask.h con la REG_SET_FIELD de amdgpu, orden, entradas y un MC de software que traduce por la
 * tabla y aplica los permisos), las copias entre superficies por la GART, y el SMU de Carrizo con un SMU
 * simulado que vigila el protocolo de smu8_smumgr.c; y lo de la r3c: el microcódigo del CP y del RLC (con los
 * archivos de verdad, primer argumento: firmware/amdgpu), los paquetes PM4 y la carga directa con un CP de software,
 * y la ISA de GCN 3 byte a byte frente a los bytes esperados de las pruebas de MC de LLVM 17 («VI»).
 *   gcc -DR600_ANFITRION -Ikernel/inc tests/gcn3d_unidad.c kernel/dispositivos/gcn_gart.c
 *       kernel/dispositivos/gcn_smu8.c kernel/dispositivos/gcn_sdma.c kernel/dispositivos/gcn_dma.c
 *       kernel/dispositivos/r600_dma_pacotes.c kernel/dispositivos/gcn_pm4.c kernel/dispositivos/gcn_isa.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gcn_gart.h"
#include "gcn_sdma.h"
#include "gcn_smu8.h"
#define GCN_GFX_SMU_TOC_T 0x20000u   /* GCN_GFX_SMU_TOC (gcn_gfx.h necesita tipos.h del kernel) */
#include "gcn_pm4.h"
#include "gcn_isa.h"

static int falhas;
#define OK(c, ...) do { if (!(c)) { falhas++; printf("FALLO %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* La REG_SET_FIELD de amdgpu con las máscaras y desplazamientos de gmc_8_1_sh_mask.h (copiados de allí a mano). */
#define CAMPO(v, mask, shift, x) (((v) & ~(uint32_t)(mask)) | (((uint32_t)(x) << (shift)) & (uint32_t)(mask)))

static void gart_valores(void)
{
    /* Lo que dejó la BIOS del 745 G3 (20261203-prueba2) y ceros en lo que no salía en el registro. */
    gcn_gart_regs_t a = { 0 }, n;
    a.l1_tlb = 0x503; a.ctx0_cntl = 0xFFFED8; a.l2_cntl = 0x000C0000u; a.l2_cntl3 = 0x80100007u; a.l2_cntl4 = 0x0003FFC1u;
    uint64_t vi = 0xF400000000ull, vf = 0xF41FFFFFFFull, tab = 0xF400A00000ull;
    char m[128] = "";
    OK(gcn_gart_planejar(&a, vi, vf, tab, tab + GCN_GART_TABELA_BYTES, 0x00123000u, &n, m, sizeof m), "planejar: %s", m);
    /* gmc_v8_0_gart_enable, campo a campo */
    uint32_t l1 = a.l1_tlb;
    l1 = CAMPO(l1, 0x1, 0, 1); l1 = CAMPO(l1, 0x2, 1, 1); l1 = CAMPO(l1, 0x18, 3, 3); l1 = CAMPO(l1, 0x40, 6, 1); l1 = CAMPO(l1, 0x20, 5, 0);
    OK(n.l1_tlb == l1 && l1 == 0x55B, "L1_TLB_CNTL %x (esperado %x)", n.l1_tlb, l1);
    uint32_t l2 = a.l2_cntl;
    l2 = CAMPO(l2, 0x1, 0, 1); l2 = CAMPO(l2, 0x2, 1, 1); l2 = CAMPO(l2, 0x200, 9, 1); l2 = CAMPO(l2, 0x400, 10, 1);
    l2 = CAMPO(l2, 0x38000, 15, 7); l2 = CAMPO(l2, 0x180000, 19, 1); l2 = CAMPO(l2, 0x800, 11, 1);
    OK(n.l2_cntl == l2, "VM_L2_CNTL %x (esperado %x)", n.l2_cntl, l2);
    OK(n.l2_cntl2 == (a.l2_cntl2 | 3u), "VM_L2_CNTL2 %x", n.l2_cntl2);
    uint32_t l3 = a.l2_cntl3;
    l3 = CAMPO(l3, 0x100000, 20, 1); l3 = CAMPO(l3, 0x3f, 0, 9); l3 = CAMPO(l3, 0xf8000, 15, 9);
    OK(n.l2_cntl3 == l3, "VM_L2_CNTL3 %x (esperado %x)", n.l2_cntl3, l3);
    uint32_t l4 = a.l2_cntl4;
    for (int b = 6; b <= 17; b++) l4 = CAMPO(l4, 1u << b, b, 0);
    OK(n.l2_cntl4 == l4 && (l4 & 0x3F) == 1 && (l4 & 0x40000) == 0, "VM_L2_CNTL4 %x (esperado %x)", n.l2_cntl4, l4);
    uint32_t c0 = a.ctx0_cntl;
    c0 = CAMPO(c0, 0x1, 0, 1); c0 = CAMPO(c0, 0x6, 1, 0); c0 = CAMPO(c0, 0x10, 4, 1);
    OK(n.ctx0_cntl == c0 && c0 == 0xFFFED9, "VM_CONTEXT0_CNTL %x (esperado %x)", n.ctx0_cntl, c0);
    OK(n.pt_inicio == 0xFF00000 && n.pt_fim == 0xFF03FFF && n.pt_base == (uint32_t)(tab >> 12) && n.falha_padrao == 0x123,
       "tabla %x-%x en %x, fallos %x", n.pt_inicio, n.pt_fim, n.pt_base, n.falha_padrao);
    OK(n.aper_baixo == 0xF400000 && n.aper_alto == 0xF41FFFF && n.aper_padrao == (uint32_t)((tab + GCN_GART_TABELA_BYTES) >> 12),
       "apertura %x-%x (%x)", n.aper_baixo, n.aper_alto, n.aper_padrao);
    OK(n.ctx0_cntl2 == 0, "CNTL2 %x", n.ctx0_cntl2);
    /* Orden: el contexto 0 lo último al encender y lo primero al apagar; al apagar, todo como estaba. */
    uint32_t s[GCN_GART_SEQ_MAX][2];
    int k = gcn_gart_seq_ligar(&n, s);
    OK(k == 14 && s[k - 1][0] == GCN_VM_CONTEXT0_CNTL && s[k - 1][1] == n.ctx0_cntl && s[0][0] == GCN_MC_APER_BAIXO &&
       s[3][0] == GCN_MC_L1_TLB_CNTL && s[4][0] == GCN_VM_L2_CNTL, "secuencia de encendido (%d)", k);
    for (int i = 0; i < k; i++)
        OK(s[i][0] == 0x1400 || s[i][0] == 0x1404 || s[i][0] == 0x1408 || s[i][0] == 0x15E0 || s[i][0] == 0x1410 || s[i][0] == 0x1430 ||
           s[i][0] == 0x1518 || s[i][0] == 0x153C || s[i][0] == 0x155C || s[i][0] == 0x157C || s[i][0] == 0x2034 ||
           s[i][0] == 0x2038 || s[i][0] == 0x203C || s[i][0] == 0x2064, "registro %x fuera de la lista de gmc_8_1_d.h", s[i][0]);
    /* gmc_8_1_d.h (en palabras) * 4 */
    OK(GCN_VM_L2_CNTL == 0x500 * 4 && GCN_VM_CONTEXT0_CNTL == 0x504 * 4 && GCN_VM_CONTEXT0_CNTL2 == 0x50c * 4 &&
       GCN_VM_INVALIDATE_REQ == 0x51e * 4 && GCN_VM_CTX0_FALHA_PAD == 0x546 * 4 && GCN_VM_CTX0_PT_BASE == 0x54f * 4 &&
       GCN_VM_CTX0_PT_INICIO == 0x557 * 4 && GCN_VM_CTX0_PT_FIM == 0x55f * 4 && GCN_VM_L2_CNTL4 == 0x578 * 4 &&
       GCN_MC_APER_BAIXO == 0x80d * 4 && GCN_MC_L1_TLB_CNTL == 0x819 * 4, "direcciones de registro");
    k = gcn_gart_seq_desligar(&a, s);
    OK(k == 14 && s[0][0] == GCN_VM_CONTEXT0_CNTL && s[0][1] == a.ctx0_cntl && s[k - 1][0] == GCN_MC_APER_BAIXO, "secuencia de apagado");
    for (int i = 0; i < k; i++) {
        uint32_t esperado = s[i][0] == GCN_MC_L1_TLB_CNTL ? a.l1_tlb : s[i][0] == GCN_VM_L2_CNTL ? a.l2_cntl :
                            s[i][0] == GCN_VM_L2_CNTL3 ? a.l2_cntl3 : s[i][0] == GCN_VM_L2_CNTL4 ? a.l2_cntl4 :
                            s[i][0] == GCN_VM_CONTEXT0_CNTL ? a.ctx0_cntl : 0u;
        OK(s[i][1] == esperado, "al apagar, %x = %x (estaba %x)", s[i][0], s[i][1], esperado);
    }
    /* Entradas */
    OK(gcn_gart_pte(0x12345000u, false) == 0x12345027ull && gcn_gart_pte(0x12345000u, true) == 0x12345067ull, "PTE");
    OK(gcn_gart_pte(0xFF12345000ull, false) == 0xFF12345027ull, "PTE de 40 bits");
    OK(!gcn_gart_pte(0x12345008u, false) && !gcn_gart_pte(0x10000000000ull, true) && !gcn_gart_pte(0, false), "PTE que no valen");
    /* Lo que no debe pasar */
    OK(!gcn_gart_planejar(&a, vi, vf, 0xF500000000ull, tab, 0x1000, &n, m, sizeof m), "tabla fuera de la VRAM");
    OK(!gcn_gart_planejar(&a, vi, vf, tab + 8, tab, 0x1000, &n, m, sizeof m), "tabla sin alinear");
    OK(!gcn_gart_planejar(&a, 0xFF00000000ull, 0xFF1FFFFFFFull, 0xFF00100000ull, 0xFF00200000ull, 0x1000, &n, m, sizeof m),
       "GART dentro de la VRAM");
    OK(!gcn_gart_planejar(&a, vi, vf, tab, tab + GCN_GART_TABELA_BYTES, 0, &n, m, sizeof m), "sin página de fallos");
    /* Revisión: la apertura AGP de la BIOS. La de amdgpu apagada (0x0FFFFFFF: 4 MB al final), 0-0 y vacía no pisan la GART;
     * una que la cubra, sí. */
    OK(gcn_gart_agp_livre(0x0FFFFFFFu, 0x0FFFFFFFu) && gcn_gart_agp_livre(0, 0) && gcn_gart_agp_livre(0, 0x100) &&
       !gcn_gart_agp_livre(0x3FFFF, 0) && !gcn_gart_agp_livre((uint32_t)(GCN_GART_MC >> 22), (uint32_t)(GCN_GART_MC >> 22)) &&
       !gcn_gart_agp_livre((uint32_t)(GCN_GART_MC >> 22) + 15u, (uint32_t)(GCN_GART_MC >> 22) + 15u) &&
       gcn_gart_agp_livre((uint32_t)(GCN_GART_MC >> 22) + 16u, (uint32_t)(GCN_GART_MC >> 22) + 16u), "apertura AGP frente a la GART");
}

/* ---------------------------------------------------------- un MC de software: VRAM, RAM y la GART */
#define VRAM_INI  0xF400000000ull
#define VRAM_TAM  (4u << 20)
#define RAM_TAM   (8u << 20)
static uint8_t *vram, *ram;
static gcn_gart_regs_t mc;          /* lo programado */
static uint64_t mc_tab;             /* dónde está la tabla (MC de la VRAM) */
static int fallos_lectura, fallos_escritura;

static uint64_t ler64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

/* Traduce como el contexto 0 con SYSTEM_ACCESS_MODE 3: dentro de la apertura, físico de la VRAM; si no, por la tabla.
 * Devuelve el puntero al byte, o NULL (fallo: va a la página por defecto, que aquí no se escribe). */
static uint8_t *mc_traduzir(uint64_t a, bool escrita)
{
    uint64_t pag = a >> 12;
    if (pag >= mc.aper_baixo && pag <= mc.aper_alto) {
        uint64_t o = a - VRAM_INI;
        return o < VRAM_TAM ? vram + o : NULL;
    }
    if (!(mc.ctx0_cntl & 1) || pag < mc.pt_inicio || pag > mc.pt_fim) { escrita ? fallos_escritura++ : fallos_lectura++; return NULL; }
    uint64_t pte = ler64(vram + (mc_tab - VRAM_INI) + (pag - mc.pt_inicio) * 8u);
    if (!(pte & GCN_PTE_VALIDA) || !(pte & GCN_PTE_LER) || (escrita && !(pte & GCN_PTE_ESCREVER))) {
        escrita ? fallos_escritura++ : fallos_lectura++;
        return NULL;
    }
    uint64_t f = (pte & 0xFFFFFFF000ull) + (a & 0xFFFu);
    return f < RAM_TAM ? ram + f : NULL;
}

/* El SDMA de software: COPY lineal y COPY_LINEAR_SUB_WINDOW, palabra a palabra por el MC. */
static int pacotes_exec;
static bool exec(void *ctx, const uint32_t *p, int n)
{
    (void)ctx;
    pacotes_exec++;
    if ((p[0] & 0xFF) != SDMA_OP_COPY) return false;
    if (((p[0] >> 8) & 0xFF) == 0 && n == SDMA_PKT_COPIAR_DW) {
        uint64_t src = p[3] | (uint64_t)p[4] << 32, dst = p[5] | (uint64_t)p[6] << 32;
        for (uint32_t i = 0; i < p[1]; i += 4) {
            uint8_t *s = mc_traduzir(src + i, false), *d = mc_traduzir(dst + i, true);
            if (s && d) memcpy(d, s, 4);
        }
        return true;
    }
    if (((p[0] >> 8) & 0xFF) == SDMA_SUBOP_JANELA && n == SDMA_PKT_JANELA_DW) {
        uint64_t src = p[1] | (uint64_t)p[2] << 32, dst = p[6] | (uint64_t)p[7] << 32;
        uint32_t ox = p[3] & 0x3FFF, oy = p[3] >> 16, sp = (p[4] >> 16) + 1, dx = p[8] & 0x3FFF, dy = p[8] >> 16, dp = (p[9] >> 16) + 1;
        uint32_t l = (p[11] & 0x3FFF) + 1, a = (p[11] >> 16) + 1;   /* VI */
        if (src & 0xFF || dst & 0xFF) return false;   /* el driver baja las bases a 256 bytes */
        for (uint32_t y = 0; y < a; y++)
            for (uint32_t x = 0; x < l; x++) {
                uint8_t *s = mc_traduzir(src + ((uint64_t)(oy + y) * sp + ox + x) * 4, false);
                uint8_t *d = mc_traduzir(dst + ((uint64_t)(dy + y) * dp + dx + x) * 4, true);
                if (s && d) memcpy(d, s, 4);
            }
        return true;
    }
    return false;
}

static void gart_copias(void)
{
    vram = calloc(1, VRAM_TAM);
    ram = calloc(1, RAM_TAM);
    gcn_gart_regs_t a = { 0 };
    a.l1_tlb = 0x503; a.ctx0_cntl = 0xFFFED8;
    mc_tab = VRAM_INI + 0x200000;
    char m[96];
    OK(gcn_gart_planejar(&a, VRAM_INI, VRAM_INI + VRAM_TAM - 1, mc_tab, mc_tab + GCN_GART_TABELA_BYTES, 0x1000, &mc, m, sizeof m), "%s", m);
    /* Toda la tabla a la página de relleno (solo lectura, RAM 0x1000); el «búfer de atrás» en páginas sueltas de la RAM,
     * en orden inverso, desde 0x10 bytes dentro de la primera (no alineado a 256). */
    uint8_t *t = vram + (mc_tab - VRAM_INI);
    for (uint32_t i = 0; i < GCN_GART_PAGINAS; i++) { uint64_t e = gcn_gart_pte(0x1000, false); memcpy(t + i * 8, &e, 8); }
    const int A = 40, passo = 1232;   /* 308 píxeles por fila */
    uint32_t desl = 0x10, np = (desl + (uint32_t)passo * A + 4095) >> 12;
    for (uint32_t i = 0; i < np; i++) {
        uint64_t f = 0x400000 - (uint64_t)(i + 1) * 4096u;
        uint64_t e = gcn_gart_pte(f, false);
        memcpy(t + i * 8, &e, 8);
    }
    /* Contenido del búfer, escrito en la RAM a través de la misma tabla (como lo vería la CPU por sus páginas). */
    for (int y = 0; y < A; y++)
        for (int x = 0; x < passo / 4; x++) {
            uint64_t g = GCN_GART_MC + desl + (uint64_t)y * passo + (uint32_t)x * 4;
            uint64_t pte = ler64(t + ((g - GCN_GART_MC) >> 12) * 8);
            uint32_t v = 0xA0000000u + (uint32_t)(y * 1000 + x);
            memcpy(ram + (pte & 0xFFFFFFF000ull) + (g & 0xFFF), &v, 4);
        }
    /* Volcado: de (5, 3) del búfer a (7, 9) de una «pantalla» de pitch 1408 px en la VRAM, por subventana y fila a fila. */
    for (int modo = 0; modo < 2; modo++) {
        memset(vram, 0, 0x100000);
        fallos_lectura = fallos_escritura = 0;
        pacotes_exec = 0;
        bool ok = gcn_copiar_superficie(modo == 0, false, exec, NULL, VRAM_INI, 1408 * 4, 7, 9, GCN_GART_MC + desl, passo, 5, 3, 250, 30);
        int dif = 0;
        for (int y = 0; y < 50; y++)
            for (int x = 0; x < 300; x++) {
                uint32_t v;
                memcpy(&v, vram + ((uint32_t)y * 1408 + (uint32_t)x) * 4, 4);
                uint32_t e = (x >= 7 && x < 257 && y >= 9 && y < 39) ? 0xA0000000u + (uint32_t)((y - 9 + 3) * 1000 + (x - 7 + 5)) : 0;
                if (v != e) dif++;
            }
        OK(ok && !dif && !fallos_lectura && !fallos_escritura && pacotes_exec == (modo == 0 ? 1 : 30),
           "volcado por la GART (%s): %d distintos, %d/%d fallos, %d paquetes", modo == 0 ? "subventana" : "filas", dif,
           fallos_lectura, fallos_escritura, pacotes_exec);
    }
    /* Escribir en una página solo de lectura no llega a la RAM (va a la por defecto). */
    fallos_escritura = 0;
    uint32_t antes;
    memcpy(&antes, ram + 0x400000 - 4096, 4);
    (void)gcn_copiar_superficie(false, false, exec, NULL, GCN_GART_MC, 64, 0, 0, VRAM_INI, 64, 0, 0, 4, 1);
    uint32_t depois;
    memcpy(&depois, ram + 0x400000 - 4096, 4);
    OK(fallos_escritura == 4 && antes == depois, "la GPU no escribe en páginas solo de lectura (%d fallos)", fallos_escritura);
    /* Vuelta: de la VRAM a páginas con escritura, empezando 1016 bytes dentro de la página y con paso L + 7. */
    for (uint32_t i = 0; i < 16; i++) {
        uint64_t e = gcn_gart_pte(0x600000 + (uint64_t)i * 8192u, true);   /* páginas no contiguas */
        memcpy(t + (2u * GCN_GART_REGIAO_PAG + i) * 8, &e, 8);
    }
    for (uint32_t i = 0; i < 64 * 1024; i += 4) { uint32_t v = 0x5000000u + i; memcpy(vram + 0x300000 + i, &v, 4); }
    memset(ram + 0x600000, 0xEE, 0x200000);
    fallos_escritura = 0;
    int lr = 40, ar = 20, pr = (lr + 7) * 4;
    bool ok = gcn_copiar_superficie(true, false, exec, NULL, GCN_GART_REGIAO_MC(2) + 1016, (uint32_t)pr, 0, 0,
                                    VRAM_INI + 0x300000, 256 * 4, 0, 2, lr, ar);
    int dif = 0, fora = 0;
    for (int i = 0; i < 16 * 1024; i++) {
        uint64_t g = GCN_GART_REGIAO_MC(2) + (uint64_t)i;
        uint8_t *b = ram + 0x600000 + (i >> 12) * 8192 + (i & 0xFFF);
        int k = i - 1016, y = k >= 0 ? k / pr : -1, x = k >= 0 ? (k % pr) / 4 : -1;
        bool dentro = k >= 0 && y < ar && x < lr;
        (void)g;
        if (dentro) {
            uint32_t v, e = 0x5000000u + (uint32_t)(((y + 2) * 256 + x) * 4);
            if ((k & 3) == 0) { memcpy(&v, b, 4); if (v != e) dif++; }
        } else if (*b != 0xEE) fora++;
    }
    OK(ok && !dif && !fora && !fallos_escritura, "vuelta por la GART: %d distintos, %d bytes fuera", dif, fora);
    /* Una base que obliga a pasar de la subventana (x + ancho más allá del paso) cae a filas. */
    pacotes_exec = 0;
    ok = gcn_copiar_superficie(true, false, exec, NULL, VRAM_INI + 0x10000, 64 * 4, 0, 0, VRAM_INI + 0x20000 + 0xF0, 64 * 4, 0, 0, 64, 3);
    OK(ok && pacotes_exec == 3, "subventana imposible: fila a fila (%d paquetes)", pacotes_exec);
    free(vram); free(ram);
}

/* ---------------------------------------------------------- el SMU simulado */
typedef struct {
    uint32_t msg, resp, arg, idx, perfil_extra, votacao;   /* D625: CG_FREQ_TRAN_VOTING_0 */
    /* D629: lo del 745 G3 (el votante no deja escribir y el SMU pone el suyo al encender el DPM), un SMU que acepta
     * EnableAllSmuFeatures sin encender el DPM, y la actividad que da GetAverageGraphicsActivity. */
    bool votacao_ro, dpm_recusa;
    uint32_t votacao_ao_ligar, atividade;
    /* D629, tercera prueba: VDDGFX en el «scoreboard» (aquí el bit 16, inventado), la carga del microcódigo
     * (DriverDramAddrHi/Lo, InitJobs, ExecuteJob y UcodeLoadStatus) y la tensión de VDDGFX. */
    uint32_t placar_extra, ucode_estado, ucode_ao_executar, dram_hi, dram_lo, vid;
    bool dram_hi_ok, dram_lo_ok, jobs_ok;
    int ocupado;               /* vueltas de lectura de RESP hasta contestar al mensaje en curso */
    int atraso, nivel_atraso;  /* lo que tarda en contestar y en cambiar de nivel */
    int nivel, nivel_boot, soft_min, soft_max, max;
    bool dpm, dpm_obrigatorio, mudo_no_minimo, arg_novo;
    int violacoes, escritas, n_msgs;
    uint32_t msgs[32], args[32];
    int prazos, prazo_restante;
} smu_sim_t;

static uint32_t sim_rd(void *c, uint32_t r)
{
    smu_sim_t *s = c;
    if (r == SMU8_RESP) {
        if (s->ocupado > 0 && --s->ocupado == 0) {
            uint32_t m = s->msg, a = s->arg;
            if (s->mudo_no_minimo && m == SMU8_MSG_SOFT_MIN) { s->ocupado = -1; return 0; }   /* no contesta nunca */
            s->resp = SMU8_OK;
            switch (m) {
            case SMU8_MSG_MAX_NIVEL: s->arg = (uint32_t)s->max; break;
            /* El «scoreboard»: el bit 21 es el DPM de la SCLK; el 19 (SCLK_DPM_MASK) aquí va siempre encendido para que
             * se note si alguien vuelve a mirar el bit del argumento de EnableAllSmuFeatures. */
            case SMU8_MSG_ESTADO: s->arg = (s->dpm ? SMU8_PLACAR_SCLK_DPM : 0u) | SMU8_SCLK_DPM | 0x800u | s->placar_extra; break;
            case SMU8_MSG_HABILITAR:
                if (a & SMU8_SCLK_DPM) { s->dpm = !s->dpm_recusa; if (s->votacao_ao_ligar) s->votacao = s->votacao_ao_ligar; }
                if (a & SMU8_VDDGFX) s->placar_extra |= 0x10000u;
                break;
            case SMU8_MSG_DRAM_HI: s->dram_hi = a; s->dram_hi_ok = true; break;
            case SMU8_MSG_DRAM_LO: s->dram_lo = a; s->dram_lo_ok = true; break;
            case SMU8_MSG_INIT_JOBS: if (!s->dram_hi_ok || !s->dram_lo_ok) s->violacoes++; s->jobs_ok = true; break;
            case SMU8_MSG_EXEC_JOB: if (!s->jobs_ok || a != 0) s->violacoes++; s->ucode_estado |= s->ucode_ao_executar; break;
            case SMU8_MSG_ATIV_GFX: s->arg = s->atividade; break;
            case SMU8_MSG_ATIV_GIO: s->arg = 0; break;
            case SMU8_MSG_DESABILITAR: if (a & SMU8_SCLK_DPM) s->dpm = false; if (a & SMU8_VDDGFX) s->placar_extra &= ~0x10000u; break;
            case SMU8_MSG_SOFT_MIN: if ((int)a > s->max) s->resp = 0xFF; else s->soft_min = (int)a; break;
            case SMU8_MSG_SOFT_MAX: if ((int)a > s->max) s->resp = 0xFF; else s->soft_max = (int)a; break;
            default: s->resp = 0xFE;
            }
            s->nivel_atraso = 3;
        }
        return s->ocupado ? 0 : s->resp;
    }
    if (r == SMU8_ARG) return s->arg;
    if (r == SMU8_MSG) return s->msg;
    if (r == SMU8_IND_INDEX) return s->idx;
    if (r == SMU8_IND_DATA) {
        if (s->idx == SMU8_IX_VOTACAO) return s->votacao;
        if (s->idx == SMU8_IX_UCODE_ESTADO) return s->ucode_estado;
        if (s->idx == SMU8_IX_FW_VERSAO) return 0x00190F00u;   /* 25.15.0 */
        if (s->idx == SMU8_IX_VID_GFX) return s->vid;
        if (s->idx != SMU8_IX_PERFIL) return 0xDEADBEEF;
        if (s->nivel_atraso > 0) s->nivel_atraso--;
        else if (!s->dpm_obrigatorio || s->dpm) {
            int alvo = s->nivel;
            if (alvo < s->soft_min) alvo = s->soft_min;
            if (alvo > s->soft_max) alvo = s->soft_max;
            s->nivel = alvo;
        }
        return s->perfil_extra | (uint32_t)s->nivel << 16;
    }
    return 0xFFFFFFFF;
}

static void sim_wr(void *c, uint32_t r, uint32_t v)
{
    smu_sim_t *s = c;
    s->escritas++;
    if (r == SMU8_ARG) { if (s->ocupado) s->violacoes++; s->arg = v; s->arg_novo = true; return; }
    if (r == SMU8_RESP) { if (s->ocupado) s->violacoes++; s->resp = v; return; }
    if (r == SMU8_MSG) {
        if (s->ocupado || s->resp != 0 || !s->arg_novo) s->violacoes++;   /* RESP a 0 y ARG antes del mensaje */
        s->msg = v; s->arg_novo = false;
        if (s->n_msgs < 32) { s->msgs[s->n_msgs] = v; s->args[s->n_msgs] = s->arg; }
        s->n_msgs++;
        s->ocupado = s->atraso;
        return;
    }
    if (r == SMU8_IND_INDEX) { s->idx = v; return; }
    if (r == SMU8_IND_DATA && s->idx == SMU8_IX_VOTACAO) { if (!s->votacao_ro) s->votacao = v; return; }   /* D625: el único que se escribe */
    if (r == SMU8_IND_DATA && s->idx == SMU8_IX_UCODE_ESTADO) { s->ucode_estado = v; return; }   /* D629: y este, a 0 antes de cargar */
    s->violacoes++;
}

static void sim_prazo(void *c, uint32_t ms) { smu_sim_t *s = c; s->prazos++; s->prazo_restante = (int)ms * 10; }
static bool sim_esgotado(void *c) { smu_sim_t *s = c; return --s->prazo_restante <= 0; }
static uint32_t sim_us(void *c) { smu_sim_t *s = c; return (uint32_t)s->escritas * 3u; }
static int linhas;
static void sim_log(void *c, const char *l) { (void)c; linhas++; if (getenv("GCN3D_VERBOSO")) printf("    [GCN-SMU] %s\n", l); }

static void smu_novo(smu_sim_t *s, smu8_io_t *io)
{
    memset(s, 0, sizeof *s);
    s->resp = SMU8_OK; s->msg = 0x39; s->atraso = 5; s->max = 4; s->nivel = s->nivel_boot = 1; s->soft_min = 1; s->soft_max = 1;
    s->idx = 0x1234; s->dpm = true; s->perfil_extra = 0x0101; s->votacao = 0x3FFFC000u;   /* el del 745 G3 */
    *io = (smu8_io_t){ s, sim_rd, sim_wr, sim_prazo, sim_esgotado, sim_us, sim_log };
}

static void smu_casos(void)
{
    smu_sim_t s;
    smu8_io_t io;
    smu8_estado_t e = { 0 };
    char m[160] = "";
    /* 1. Normal (DPM ya encendido): GetMaxSclkLevel, GetFeatureStatus, SoftMin y SoftMax al 4; al soltar, margen 0-4. */
    smu_novo(&s, &io);
    bool ok = smu8_subir(&io, SMU8_MODO_ALTO, &e, m, sizeof m);
    OK(ok && e.nivel_antes == 1 && e.nivel_max == 4 && e.nivel_depois == 4 && s.nivel == 4 && e.tocado && !s.violacoes &&
       s.n_msgs == 4 && s.msgs[0] == SMU8_MSG_MAX_NIVEL && s.msgs[1] == SMU8_MSG_ESTADO && s.msgs[2] == SMU8_MSG_SOFT_MIN &&
       s.args[2] == 4 && s.msgs[3] == SMU8_MSG_SOFT_MAX && s.args[3] == 4 && s.idx == 0x1234,
       "subir: ok %d, %u -> %u (max %u), nivel %d, %d mensajes, %d violaciones, indice %x: %s", ok, e.nivel_antes, e.nivel_depois,
       e.nivel_max, s.nivel, s.n_msgs, s.violacoes, s.idx, m);
    ok = smu8_restaurar(&io, &e, m, sizeof m);
    /* Con el DPM de la BIOS encendido: todo el margen otra vez (unforce), sin fijar el nivel que se leyó al arrancar. */
    OK(ok && s.n_msgs == 6 && s.msgs[4] == SMU8_MSG_SOFT_MIN && s.args[4] == 0 && s.msgs[5] == SMU8_MSG_SOFT_MAX && s.args[5] == 4 &&
       s.soft_min == 0 && s.soft_max == 4 && !e.tocado && !s.violacoes && s.dpm, "restaurar: %d mensajes, margen %d-%d", s.n_msgs,
       s.soft_min, s.soft_max);
    OK(smu8_restaurar(&io, &e, m, sizeof m) && s.n_msgs == 6, "restaurar dos veces no manda nada");
    /* 2. El SMU no ha contestado al último mensaje de la BIOS: no se escribe nada. */
    smu_novo(&s, &io);
    s.resp = 0;
    ok = smu8_subir(&io, SMU8_MODO_ALTO, &e, m, sizeof m);
    OK(!ok && !s.n_msgs && s.escritas <= 4 && !e.tocado, "RESP 0 al empezar: %d escrituras (solo el índice), %d mensajes", s.escritas, s.n_msgs);
    /* 3. Deja de contestar en SoftMin: no se manda nada más y no se puede deshacer. */
    smu_novo(&s, &io);
    s.mudo_no_minimo = true;
    ok = smu8_subir(&io, SMU8_MODO_ALTO, &e, m, sizeof m);
    int n = s.n_msgs;
    OK(!ok && e.mudo && s.msgs[n - 1] == SMU8_MSG_SOFT_MIN && !s.violacoes, "mudo en SoftMin: %d mensajes", n);
    OK(!smu8_restaurar(&io, &e, m, sizeof m) && s.n_msgs == n, "mudo: restaurar no manda nada");
    OK(!smu8_subir(&io, SMU8_MODO_ALTO, &e, m, sizeof m) && s.n_msgs == n, "mudo: subir otra vez no manda nada");
    e = (smu8_estado_t){ 0 };   /* otro arranque */
    /* 4. GetMaxSclkLevel da algo raro: no se toca. */
    smu_novo(&s, &io);
    s.max = 9;
    ok = smu8_subir(&io, SMU8_MODO_ALTO, &e, m, sizeof m);
    OK(!ok && !e.tocado && s.n_msgs == 2, "máximo 9: no se toca (%d mensajes)", s.n_msgs);
    e = (smu8_estado_t){ 0 };   /* otro arranque */
    /* 5. Modo dpm con el DPM apagado: se enciende y al soltar se apaga. */
    smu_novo(&s, &io);
    s.dpm = false; s.dpm_obrigatorio = true;
    ok = smu8_subir(&io, SMU8_MODO_DPM, &e, m, sizeof m);
    OK(ok && s.dpm && e.dpm_ligado && !e.dpm_antes && s.msgs[2] == SMU8_MSG_HABILITAR && s.args[2] == SMU8_SCLK_DPM && s.nivel == 4,
       "dpm: %s", m);
    ok = smu8_restaurar(&io, &e, m, sizeof m);
    OK(ok && !s.dpm && s.msgs[s.n_msgs - 1] == SMU8_MSG_DESABILITAR && s.nivel == 1 && !s.violacoes, "dpm restaurado");
    e = (smu8_estado_t){ 0 };   /* otro arranque */
    /* 6. Alto con el DPM apagado: el SMU acepta pero el nivel no cambia (el registro lo dice). */
    smu_novo(&s, &io);
    s.dpm = false; s.dpm_obrigatorio = true;
    ok = smu8_subir(&io, SMU8_MODO_ALTO, &e, m, sizeof m);
    OK(ok && e.nivel_depois == 1 && !e.us_subir && !e.dpm_antes && !s.dpm, "alto sin DPM: nivel %u", e.nivel_depois);
    (void)smu8_restaurar(&io, &e, m, sizeof m);
    /* 7. Mensajes que no son de este módulo: no se mandan. */
    smu_novo(&s, &io);
    e = (smu8_estado_t){ 0 };
    OK(smu8_mensagem(&io, &e, 0x37 /* LoadUcodes */, 0, NULL) == -1 && !s.n_msgs && !s.escritas, "LoadUcodes no se manda");
    e = (smu8_estado_t){ 0 };   /* otro arranque */
    /* 7b. Revisión: modo dpm con el DPM de la BIOS ya encendido: ni se enciende ni, al soltar, se apaga. */
    smu_novo(&s, &io);
    e = (smu8_estado_t){ 0 };
    ok = smu8_subir(&io, SMU8_MODO_DPM, &e, m, sizeof m);
    bool habilitou = false;
    for (int i = 0; i < s.n_msgs && i < 32; i++) habilitou |= s.msgs[i] == SMU8_MSG_HABILITAR;
    OK(ok && e.dpm_antes && !e.dpm_ligado && !habilitou && s.nivel == 4, "dpm con el DPM de la BIOS encendido: no se enciende otra vez");
    ok = smu8_restaurar(&io, &e, m, sizeof m);
    bool desabilitou = false;
    for (int i = 0; i < s.n_msgs && i < 32; i++) desabilitou |= s.msgs[i] == SMU8_MSG_DESABILITAR;
    OK(ok && s.dpm && !desabilitou && s.soft_min == 0 && s.soft_max == 4, "dpm de la BIOS: al soltar sigue encendido, margen %d-%d",
       s.soft_min, s.soft_max);
    e = (smu8_estado_t){ 0 };
    /* 9. Libre (revisión tras el 745 G3: con la SCLK fija sube a 75 °C): DPM apagado por la BIOS -> se enciende y se deja
     * todo el margen (SoftMin 0, SoftMax 4) sin forzar; el suelo sube con trabajo 3D y baja en reposo; al soltar, el nivel
     * del arranque y el DPM apagado otra vez. */
    smu_novo(&s, &io);
    e = (smu8_estado_t){ 0 };
    s.dpm = false; s.dpm_obrigatorio = true; s.soft_min = s.soft_max = 1;
    ok = smu8_subir(&io, SMU8_MODO_LIVRE, &e, m, sizeof m);
    /* D629: tras EnableAllSmuFeatures, GetFeatureStatus otra vez para ver si el DPM se encendió de verdad. */
    OK(ok && s.dpm && e.dpm_ligado && s.msgs[2] == SMU8_MSG_HABILITAR && s.msgs[3] == SMU8_MSG_ESTADO && s.msgs[4] == SMU8_MSG_SOFT_MIN &&
       s.args[4] == 0 && s.msgs[5] == SMU8_MSG_SOFT_MAX && s.args[5] == 4 && s.n_msgs == 6 && s.soft_min == 0 && s.soft_max == 4 &&
       !s.violacoes && e.dpm_confirmado && e.votacao_fica, "libre: %d mensajes, margen %d-%d: %s", s.n_msgs, s.soft_min, s.soft_max, m);
    /* D625: los votantes de amdgpu (smu8_program_voting_clients) antes de soltar el DPM; el índice como estaba. */
    OK(s.votacao == SMU8_VOTACAO_AMDGPU && e.votacao_tocada && e.votacao_antes == 0x3FFFC000u && s.idx == 0x1234,
       "libre: CG_FREQ_TRAN_VOTING_0 %x (esperado %x)", s.votacao, SMU8_VOTACAO_AMDGPU);
    OK(smu8_piso(&io, &e, 4, m, sizeof m) && s.soft_min == 4 && s.msgs[6] == SMU8_MSG_SOFT_MIN && s.args[6] == 4, "piso 4 (trabajo 3D)");
    s.idx = SMU8_IX_PERFIL;
    for (int k = 0; k < 8; k++) (void)sim_rd(&s, SMU8_IND_DATA);   /* el SMU se mueve */
    s.idx = 0x1234;
    OK(s.nivel == 4, "con el suelo en 4 el nivel sube (%d)", s.nivel);
    OK(smu8_piso(&io, &e, 0, m, sizeof m) && s.soft_min == 0, "piso 0 (reposo)");
    OK(!smu8_piso(&io, &e, 5, m, sizeof m) && s.n_msgs == 8, "piso por encima del maximo: nada");
    ok = smu8_restaurar(&io, &e, m, sizeof m);
    OK(ok && !s.dpm && s.msgs[s.n_msgs - 1] == SMU8_MSG_DESABILITAR && !e.tocado && !s.violacoes, "libre restaurado: %s", m);
    OK(s.votacao == 0x3FFFC000u && !e.votacao_tocada, "libre restaurado: los votantes de la BIOS otra vez (%x)", s.votacao);
    OK(!smu8_piso(&io, &e, 4, m, sizeof m) && s.msgs[s.n_msgs - 1] == SMU8_MSG_DESABILITAR, "tras soltar, el piso no manda nada");
    /* 10. Libre con el DPM de la BIOS encendido: no se manda Enable; al soltar, el margen sigue entero y el DPM encendido. */
    smu_novo(&s, &io);
    e = (smu8_estado_t){ 0 };
    ok = smu8_subir(&io, SMU8_MODO_LIVRE, &e, m, sizeof m);
    OK(ok && e.dpm_antes && !e.dpm_ligado && s.n_msgs == 4 && s.msgs[2] == SMU8_MSG_SOFT_MIN && s.args[2] == 0, "libre con DPM: %s", m);
    ok = smu8_restaurar(&io, &e, m, sizeof m);
    OK(ok && s.dpm && s.soft_min == 0 && s.soft_max == 4 && !s.violacoes, "libre con DPM restaurado");
    e = (smu8_estado_t){ 0 };
    /* 11 (D629). Lo del 745 G3: CG_FREQ_TRAN_VOTING_0 no deja escribir (c007cfff) y al encender el DPM el SMU pone
     * 3fffc000; la actividad se pregunta sin línea en el registro; al soltar todo como antes y sin violar el protocolo. */
    smu_novo(&s, &io);
    e = (smu8_estado_t){ 0 };
    s.dpm = false; s.dpm_obrigatorio = true; s.votacao = 0xC007CFFFu; s.votacao_ro = true; s.votacao_ao_ligar = 0x3FFFC000u;
    s.atividade = 37;
    ok = smu8_subir(&io, SMU8_MODO_LIVRE, &e, m, sizeof m);
    OK(ok && e.dpm_confirmado && !e.votacao_fica && e.votacao_tocada && e.votacao_antes == 0xC007CFFFu && s.votacao == 0x3FFFC000u &&
       !s.violacoes, "745 G3: el votante no se queda (%x) y se dice; DPM confirmado", s.votacao);
    int l0 = linhas, n0 = s.n_msgs;
    uint32_t at = 0;
    OK(smu8_atividade(&io, &e, &at) && at == 37 && linhas == l0 && s.n_msgs == n0 + 1 && s.msgs[n0] == SMU8_MSG_ATIV_GFX && !e.calado,
       "actividad: %u %% sin línea en el registro", at);
    ok = smu8_restaurar(&io, &e, m, sizeof m);
    OK(ok && !s.dpm && !e.tocado && !s.violacoes, "745 G3 restaurado: %s", m);
    /* 12 (D629). El SMU acepta EnableAllSmuFeatures pero no enciende el DPM: se ve en el «scoreboard». */
    smu_novo(&s, &io);
    e = (smu8_estado_t){ 0 };
    s.dpm = false; s.dpm_recusa = true;
    ok = smu8_subir(&io, SMU8_MODO_LIVRE, &e, m, sizeof m);
    OK(ok && e.dpm_ligado && !e.dpm_confirmado && e.funcoes_depois != 0xFFFFFFFFu && !(e.funcoes_depois & SMU8_PLACAR_SCLK_DPM),
       "SMU que no enciende el DPM: se nota (%x)", e.funcoes_depois);
    (void)smu8_restaurar(&io, &e, m, sizeof m);
    smu_novo(&s, &io);
    e = (smu8_estado_t){ 0 };
    s.atividade = 5;
    OK(smu8_mensagem(&io, &e, SMU8_MSG_ATIV_GIO, 0, &at) == SMU8_OK && SMU8_MSG_ATIV_GFX == 0x269u, "GetAverageGioActivity se deja");
    e = (smu8_estado_t){ 0 };
    /* 13 (D629). La tabla de la carga por el SMU (smu_ucode_xfer_cz.h): JobList en IGNORE_JOB y las tareas enlazadas. */
    uint32_t toc[SMU8_TOC_PALAVRAS(4)];
    smu8_tarefa_t t4[4] = { { SMU8_UC_CE, 0xF4008F0000ull + 0x21000u, 8576 }, { SMU8_UC_PFP, 0xF4008F0000ull + 0x24000u, 16768 },
                            { SMU8_UC_ME, 0xF4008F0000ull + 0x29000u, 16768 }, { SMU8_UC_RLC_G, 0xF4008F0000ull + 0x2E000u, 12288 } };
    OK(smu8_toc_montar(toc, SMU8_TOC_PALAVRAS(4), t4, 4) == 24 && toc[0] == 0xFFFFFFFFu && toc[7] == 0xFFFFFFFFu &&
       toc[8] == 0x00010201u && toc[9] == 0xF4u && toc[10] == 0x008F0000u + 0x21000u && toc[11] == 8576u &&
       toc[12] == 0x00020301u && toc[16] == 0x00030401u && toc[20] == 0xFFFF0801u && toc[23] == 12288u,
       "tabla: %x %x %x %x / %x", toc[8], toc[9], toc[10], toc[11], toc[20]);
    OK(!smu8_toc_montar(toc, SMU8_TOC_PALAVRAS(4) - 1u, t4, 4) && !smu8_toc_montar(toc, 64, t4, 0), "tabla: sin sitio o vacía, nada");
    OK(SMU8_UC_BIT(SMU8_UC_RLC_G) == 0x100u && SMU8_UC_BIT(SMU8_UC_CE) == 4u && SMU8_IX_UCODE_ESTADO == 0x1001FF98u &&
       SMU8_MSG_EXEC_JOB == 0x254u && SMU8_MSG_INIT_JOBS == 0x252u && SMU8_MSG_DRAM_HI == 0x33u && SMU8_MV_VID(0x58000000u) == 1000u,
       "constantes de la carga por el SMU");
    /* 14 (D629). El GFX encendido: VDDGFX estaba encendido (cambia el marcador y vuelve al soltar), las CU no salen en el
     * marcador (no se devuelven); no toca nada de la SCLK. */
    smu_novo(&s, &io);
    e = (smu8_estado_t){ 0 };
    smu8_gfx_t g;
    memset(&g, 0, sizeof g);
    s.placar_extra = 0x10000u; s.vid = 0x58000000u;
    ok = smu8_gfx_manter(&io, &e, &g, m, sizeof m);
    OK(ok && g.desligadas == SMU8_VDDGFX && g.gfx_mantido && !(s.placar_extra & 0x10000u) && !e.tocado && s.n_msgs == 6 &&
       s.msgs[1] == SMU8_MSG_DESABILITAR && s.args[1] == SMU8_VDDGFX && s.msgs[4] == SMU8_MSG_DESABILITAR && s.args[4] == SMU8_GFX_CU_PG &&
       g.vid_antes == 0x58000000u && !s.violacoes, "GFX encendido: %x apagadas, %d mensajes", g.desligadas, s.n_msgs);
    smu8_gfx_soltar(&io, &e, &g);
    OK((s.placar_extra & 0x10000u) && s.msgs[6] == SMU8_MSG_HABILITAR && s.args[6] == SMU8_VDDGFX && !g.desligadas && !s.violacoes,
       "GFX soltado: VDDGFX otra vez como estaba");
    int n1 = s.n_msgs;
    smu8_gfx_soltar(&io, &e, &g);
    OK(s.n_msgs == n1, "soltar dos veces no manda nada");
    /* 15 (D629). La carga: UcodeLoadStatus a 0, DriverDramAddrHi/Lo, InitJobs, ExecuteJob(0) y los bits pedidos. */
    smu_novo(&s, &io);
    e = (smu8_estado_t){ 0 };
    memset(&g, 0, sizeof g);
    s.ucode_estado = 0x3u; s.ucode_ao_executar = 0x11Cu;
    ok = smu8_carregar_ucode(&io, &e, &g, 0xF4008F0000ull + GCN_GFX_SMU_TOC_T, 0x11Cu, m, sizeof m);
    OK(ok && g.carregado && g.estado_antes == 3u && g.estado_depois == 0x11Cu && s.n_msgs == 4 && s.msgs[0] == SMU8_MSG_DRAM_HI &&
       s.args[0] == 0xF4u && s.msgs[1] == SMU8_MSG_DRAM_LO && s.args[1] == 0x008F0000u + GCN_GFX_SMU_TOC_T &&
       s.msgs[2] == SMU8_MSG_INIT_JOBS && s.msgs[3] == SMU8_MSG_EXEC_JOB && s.args[3] == 0 && g.versao == 0x00190F00u && !e.tocado &&
       !s.violacoes, "carga por el SMU: %s (%x)", ok ? "bien" : m, g.estado_depois);
    smu_novo(&s, &io);
    e = (smu8_estado_t){ 0 };
    s.ucode_ao_executar = 0x01Cu;   /* sin el RLC */
    ok = smu8_carregar_ucode(&io, &e, &g, 0xF4008F0000ull + GCN_GFX_SMU_TOC_T, 0x11Cu, m, sizeof m);
    OK(!ok && !g.carregado && strstr(m, "no cargo todo") && g.estado_depois == 0x1Cu && !s.violacoes, "carga incompleta: %s", m);
    smu_novo(&s, &io);
    e = (smu8_estado_t){ 0 };
    s.mudo_no_minimo = false; s.atraso = 0x7FFFFFFF;   /* no contesta a nada */
    ok = smu8_carregar_ucode(&io, &e, &g, 0xF4008F0000ull, 0x11Cu, m, sizeof m);
    OK(!ok && e.mudo && s.n_msgs == 1 && strstr(m, "SIN RESPUESTA"), "carga con el SMU mudo: %s (%d mensajes)", m, s.n_msgs);
    e = (smu8_estado_t){ 0 };
    /* 8. Ya en el máximo: nada que cambiar. */
    smu_novo(&s, &io);
    s.nivel = s.nivel_boot = 4; s.soft_min = s.soft_max = 4;
    ok = smu8_subir(&io, SMU8_MODO_ALTO, &e, m, sizeof m);
    OK(ok && !e.tocado && s.n_msgs == 2, "ya en el máximo: %d mensajes", s.n_msgs);
    OK(s.votacao == 0x3FFFC000u, "alto no toca los votantes (D625: solo dpm y libre)");
    OK(SMU8_MSG == 0x1c0 * 4 && SMU8_RESP == 0x1d0 * 4 && SMU8_ARG == 0x1e0 * 4 && SMU8_IND_INDEX == 0x180 * 4 && SMU8_IND_DATA == 0x181 * 4,
       "direcciones de smu_8_0_d.h");
}


/* ---- r3c: ISA (bytes esperados de llvm/test/MC/AMDGPU, «VI»), PM4 y microcódigo ---- */
static void igual_bytes(const char *que, const gcn_isa_t *b, const uint8_t *esp, uint32_t n)
{
    OK(!b->erro && b->n * 4u == n && memcmp(b->p, esp, n) == 0, "%s: %u palabras%s (%02x %02x %02x %02x ...)", que, b->n,
       b->erro ? ", con error" : "", ((const uint8_t *)b->p)[0], ((const uint8_t *)b->p)[1], ((const uint8_t *)b->p)[2],
       ((const uint8_t *)b->p)[3]);
}
#define ISA(que, chamada, ...) do { uint32_t buf[4] = {0}; gcn_isa_t b; gcn_isa_iniciar(&b, buf, 4); chamada; \
        const uint8_t e[] = { __VA_ARGS__ }; igual_bytes(que, &b, e, sizeof e); } while (0)

static void isa_casos(void)
{
    const uint8_t v0[4] = { 0, 0, 0, 0 };
    ISA("s_endpgm", gcn_s_endpgm(&b), 0x00, 0x00, 0x81, 0xbf);
    ISA("s_waitcnt 0x3141", gcn_s_waitcnt(&b, 0x3141), 0x41, 0x31, 0x8c, 0xbf);
    ISA("s_nop 0x3141", gcn_s_nop(&b, 0x3141), 0x41, 0x31, 0x80, 0xbf);
    ISA("s_mov_b32 s5, s1", gcn_sop1(&b, GCN_SOP1_MOV_B32, 5, GCN_S(1), 0), 0x01, 0x00, 0x85, 0xbe);
    ISA("s_mov_b32 m0, s1", gcn_sop1(&b, GCN_SOP1_MOV_B32, GCN_M0, GCN_S(1), 0), 0x01, 0x00, 0xfc, 0xbe);
    ISA("s_mov_b32 s5, 0x3f717273", gcn_sop1(&b, GCN_SOP1_MOV_B32, 5, GCN_LITERAL, 0x3f717273), 0xff, 0x00, 0x85, 0xbe, 0x73, 0x72, 0x71, 0x3f);
    ISA("s_mov_b64 exec, s[2:3]", gcn_sop1(&b, GCN_SOP1_MOV_B64, GCN_EXEC_LO, GCN_S(2), 0), 0x02, 0x01, 0xfe, 0xbe);
    ISA("s_wqm_b64 s[10:11], s[2:3]", gcn_sop1(&b, GCN_SOP1_WQM_B64, 10, GCN_S(2), 0), 0x02, 0x07, 0x8a, 0xbe);
    ISA("v_mov_b32 v5, v1", gcn_vop1(&b, GCN_VOP1_MOV_B32, 5, GCN_V(1), 0), 0x01, 0x03, 0x0a, 0x7e);
    ISA("v_mov_b32 v5, s1", gcn_vop1(&b, GCN_VOP1_MOV_B32, 5, GCN_S(1), 0), 0x01, 0x02, 0x0a, 0x7e);
    ISA("v_mov_b32 v5, 0xaf123456", gcn_vop1(&b, GCN_VOP1_MOV_B32, 5, GCN_LITERAL, 0xaf123456), 0xff, 0x02, 0x0a, 0x7e, 0x56, 0x34, 0x12, 0xaf);
    ISA("v_mov_b32 v255, v1", gcn_vop1(&b, GCN_VOP1_MOV_B32, 255, GCN_V(1), 0), 0x01, 0x03, 0xfe, 0x7f);
    ISA("v_rcp_f32 v5, v1", gcn_vop1(&b, GCN_VOP1_RCP_F32, 5, GCN_V(1), 0), 0x01, 0x45, 0x0a, 0x7e);
    ISA("v_sqrt_f32 v5, v1", gcn_vop1(&b, GCN_VOP1_SQRT_F32, 5, GCN_V(1), 0), 0x01, 0x4f, 0x0a, 0x7e);   /* D640 */
    ISA("v_cvt_f32_u32 v5, v1", gcn_vop1(&b, GCN_VOP1_CVT_F32_U32, 5, GCN_V(1), 0), 0x01, 0x0d, 0x0a, 0x7e);
    ISA("v_mul_f32 v5, v1, v2", gcn_vop2(&b, GCN_VOP2_MUL_F32, 5, GCN_V(1), 2, 0), 0x01, 0x05, 0x0a, 0x0a);
    ISA("v_mul_f32 v5, s1, v2", gcn_vop2(&b, GCN_VOP2_MUL_F32, 5, GCN_S(1), 2, 0), 0x01, 0x04, 0x0a, 0x0a);
    ISA("v_mul_f32 v5, 0.5, v2", gcn_vop2(&b, GCN_VOP2_MUL_F32, 5, GCN_F_MEIO, 2, 0), 0xf0, 0x04, 0x0a, 0x0a);
    ISA("v_mul_f32 v255, v1, v2", gcn_vop2(&b, GCN_VOP2_MUL_F32, 255, GCN_V(1), 2, 0), 0x01, 0x05, 0xfe, 0x0b);
    ISA("v_mul_f32 v5, v255, v2", gcn_vop2(&b, GCN_VOP2_MUL_F32, 5, GCN_V(255), 2, 0), 0xff, 0x05, 0x0a, 0x0a);
    ISA("v_mul_f32 v5, v1, v255", gcn_vop2(&b, GCN_VOP2_MUL_F32, 5, GCN_V(1), 255, 0), 0x01, 0xff, 0x0b, 0x0a);
    ISA("v_add_f32 v5, v1, v2", gcn_vop2(&b, GCN_VOP2_ADD_F32, 5, GCN_V(1), 2, 0), 0x01, 0x05, 0x0a, 0x02);
    ISA("v_sub_f32 v5, v1, v2", gcn_vop2(&b, GCN_VOP2_SUB_F32, 5, GCN_V(1), 2, 0), 0x01, 0x05, 0x0a, 0x04);
    ISA("v_mac_f32 v5, v1, v2", gcn_vop2(&b, GCN_VOP2_MAC_F32, 5, GCN_V(1), 2, 0), 0x01, 0x05, 0x0a, 0x2c);
    ISA("v_max_f32 v5, v1, v2", gcn_vop2(&b, GCN_VOP2_MAX_F32, 5, GCN_V(1), 2, 0), 0x01, 0x05, 0x0a, 0x16);
    ISA("v_min_f32 v5, v1, v2", gcn_vop2(&b, GCN_VOP2_MIN_F32, 5, GCN_V(1), 2, 0), 0x01, 0x05, 0x0a, 0x14);
    ISA("v_mul_f32_e64 v5, v1, v2", gcn_vop3(&b, GCN_VOP3_DE_VOP2(GCN_VOP2_MUL_F32), 5, GCN_V(1), GCN_V(2), 0, 0),
        0x05, 0x00, 0x05, 0xd1, 0x01, 0x05, 0x02, 0x00);
    ISA("v_mad_f32 v9, 0.5, v5, -v8", gcn_vop3(&b, GCN_VOP3_MAD_F32, 9, GCN_F_MEIO, GCN_V(5), GCN_V(8), 4),
        0x09, 0x00, 0xc1, 0xd1, 0xf0, 0x0a, 0x22, 0x84);
    ISA("v_interp_p1_f32 v5, v1, attr0.x", gcn_vintrp(&b, GCN_INTERP_P1, 5, 1, 0, 0), 0x01, 0x00, 0x14, 0xd4);
    ISA("v_interp_p2_f32 v5, v1, attr0.x", gcn_vintrp(&b, GCN_INTERP_P2, 5, 1, 0, 0), 0x01, 0x00, 0x15, 0xd4);
    ISA("v_interp_mov_f32 v5, p10, attr0.x", gcn_vintrp(&b, GCN_INTERP_MOV, 5, 0, 0, 0), 0x00, 0x00, 0x16, 0xd4);
    ISA("v_interp_mov_f32 v5, p10, attr1.x", gcn_vintrp(&b, GCN_INTERP_MOV, 5, 0, 1, 0), 0x00, 0x04, 0x16, 0xd4);
    ISA("v_interp_mov_f32 v5, p10, attr0.y", gcn_vintrp(&b, GCN_INTERP_MOV, 5, 0, 0, 1), 0x00, 0x01, 0x16, 0xd4);
    ISA("exp mrt0 v0, v0, v0, v0", gcn_exp(&b, GCN_EXP_MRT(0), 0xF, v0, false, false, false), 0x0f, 0x00, 0x00, 0xc4, 0, 0, 0, 0);
    ISA("exp pos0 v0, v0, v0, v0", gcn_exp(&b, GCN_EXP_POS(0), 0xF, v0, false, false, false), 0xcf, 0x00, 0x00, 0xc4, 0, 0, 0, 0);
    ISA("exp param0 v0, v0, v0, v0", gcn_exp(&b, GCN_EXP_PARAM(0), 0xF, v0, false, false, false), 0x0f, 0x02, 0x00, 0xc4, 0, 0, 0, 0);
    ISA("exp mrt0 ... done compr vm", gcn_exp(&b, GCN_EXP_MRT(0), 0xF, v0, true, true, true), 0x0f, 0x1c, 0x00, 0xc4, 0, 0, 0, 0);
    { const uint8_t vs[4] = { 1, 2, 3, 4 };
      ISA("exp: vsrc0-3 por bytes", gcn_exp(&b, GCN_EXP_MRT(0), 0xF, vs, false, false, false), 0x0f, 0x00, 0x00, 0xc4, 1, 2, 3, 4); }
    ISA("s_load_dwordx4 s[20:23], s[2:3], 0x7ffff", gcn_smem(&b, GCN_SMEM_LOAD_DWORDX4, 20, 2, true, 0x7ffff),
        0x01, 0x05, 0x0a, 0xc0, 0xff, 0xff, 0x07, 0x00);
    ISA("s_load_dwordx4 s[20:23], s[2:3], s2", gcn_smem(&b, GCN_SMEM_LOAD_DWORDX4, 20, 2, false, 2),
        0x01, 0x05, 0x08, 0xc0, 0x02, 0x00, 0x00, 0x00);
    ISA("s_load_dwordx8 s[20:27], s[2:3], s2", gcn_smem(&b, GCN_SMEM_LOAD_DWORDX8, 20, 2, false, 2),
        0x01, 0x05, 0x0c, 0xc0, 0x02, 0x00, 0x00, 0x00);
    ISA("s_load_dword s5, s[2:3], 0x7ffff", gcn_smem(&b, GCN_SMEM_LOAD_DWORD, 5, 2, true, 0x7ffff),
        0x41, 0x01, 0x02, 0xc0, 0xff, 0xff, 0x07, 0x00);
    ISA("buffer_load_format_xyzw v[5:8], v0, s[8:11], s3 idxen offset:4095",
        gcn_mubuf(&b, GCN_MUBUF_LOAD_FORMAT_XYZW, 5, 0, 8, GCN_S(3), 4095, true, false), 0xff, 0x2f, 0x0c, 0xe0, 0x00, 0x05, 0x02, 0x03);
    ISA("buffer_load_format_xyzw v[5:8], off, s[8:11], s3", gcn_mubuf(&b, GCN_MUBUF_LOAD_FORMAT_XYZW, 5, 0, 8, GCN_S(3), 0, false, false),
        0x00, 0x00, 0x0c, 0xe0, 0x00, 0x05, 0x02, 0x03);
    ISA("image_sample v[5:8], v1, s[8:15], s[12:15] dmask:0xf", gcn_mimg(&b, GCN_MIMG_SAMPLE, 5, 1, 8, 12, 0xF),
        0x00, 0x0f, 0x80, 0xf0, 0x01, 0x05, 0x62, 0x00);
    /* Lo que no vale no se escribe. */
    { uint32_t buf[4]; gcn_isa_t b; gcn_isa_iniciar(&b, buf, 4);
      OK(!gcn_vop3(&b, GCN_VOP3_MAD_F32, 1, GCN_LITERAL, GCN_V(1), GCN_V(2), 0) && b.erro && b.n == 0, "VOP3 con literal (no existe en VI)");
      gcn_isa_iniciar(&b, buf, 4);
      OK(!gcn_mubuf(&b, 3, 1, 0, 6, 0, 0, true, false) && b.n == 0, "MUBUF con srsrc no multiplo de 4");
      gcn_isa_iniciar(&b, buf, 4);
      OK(!gcn_smem(&b, 2, 4, 3, true, 0) && b.n == 0, "SMEM con sbase impar");
      gcn_isa_iniciar(&b, buf, 1);
      OK(!gcn_sop1(&b, 0, 5, GCN_LITERAL, 1) && b.n == 0, "sin sitio para el literal");
      gcn_isa_iniciar(&b, buf, 4);
      OK(GCN_ESPERA_VM0 == 0x0F70u && GCN_ESPERA_LGKM0 == 0xC07Fu, "s_waitcnt vmcnt(0) = 0xf70, lgkmcnt(0) = 0xc07f"); }

    /* Los sombreadores del triángulo: tamaño, que acaban en s_endpgm, la exportación con done y el M0 primero. */
    uint32_t vs[32], ps[32];
    uint32_t nvs = gcn_isa_vs_cor(vs, 32), nps = gcn_isa_ps_cor(ps, 32);
    OK(nvs == 10 && vs[nvs - 1] == 0xBF810000u, "VS de color: %u palabras", nvs);
    OK(nvs && vs[0] == 0xE00C2000u && vs[1] == 0x80000100u && vs[2] == 0xE00C2010u && vs[3] == 0x80000500u,
       "VS: las dos cargas del vertice (v[1:4] y v[5:8], idxen, offset 16)");
    OK(nvs && vs[4] == 0xBF8C0F70u && vs[5] == 0xC400020Fu && vs[7] == 0xC40008CFu && vs[8] == 0x04030201u,
       "VS: espera, param0 y pos0 con done");
    OK(nps == 12 && ps[nps - 1] == 0xBF810000u && ps[0] == 0xBEFC0000u, "PS de color: %u palabras, M0 primero", nps);
    OK(nps && ps[1] == 0xD4080000u && ps[2] == 0xD4090001u && ps[7] == 0xD4140300u && ps[8] == 0xD4150301u,
       "PS: interpolacion p1/p2 de las cuatro componentes");
    OK(nps && ps[9] == 0xC400180Fu && ps[10] == 0x05040302u, "PS: mrt0 con done y vm");
    OK(gcn_isa_vs_cor(vs, 9) == 0 && gcn_isa_ps_cor(ps, 11) == 0, "sin sitio, 0");
}

/* Un CP de software para la carga directa: guarda lo escrito en cada puerto como el contador del CP. */
typedef struct {
    uint32_t me_cntl, rlc_cntl;
    uint32_t addr[4], escritos[4], versao[4], soma[4];   /* PFP, CE, ME, RLC */
    int erros_ordem, escritas;
} cp_sim_t;
static int porto(uint32_t r, bool *e_addr)
{
    static const uint32_t a[4] = { GCN_mmCP_PFP_UCODE_ADDR, GCN_mmCP_CE_UCODE_ADDR, GCN_mmCP_ME_RAM_WADDR, GCN_mmRLC_GPM_UCODE_ADDR };
    static const uint32_t d[4] = { GCN_mmCP_PFP_UCODE_DATA, GCN_mmCP_CE_UCODE_DATA, GCN_mmCP_ME_RAM_DATA, GCN_mmRLC_GPM_UCODE_DATA };
    for (int i = 0; i < 4; i++) {
        if (r == a[i]) { *e_addr = true; return i; }
        if (r == d[i]) { *e_addr = false; return i; }
    }
    return -1;
}
static uint32_t cp_rd(void *c, uint32_t r)
{
    cp_sim_t *s = c;
    return r == GCN_mmCP_ME_CNTL ? s->me_cntl : r == GCN_mmRLC_CNTL ? s->rlc_cntl : 0xDEADu;
}
static void cp_wr(void *c, uint32_t r, uint32_t v)
{
    cp_sim_t *s = c;
    s->escritas++;
    bool ea;
    int p = porto(r, &ea);
    if (r == GCN_mmCP_ME_CNTL) { s->me_cntl = v; return; }
    if (p < 0) { s->erros_ordem++; return; }
    /* El microcódigo del CP solo con el CP parado. */
    if (p < 3 && (s->me_cntl & GCN_CP_ME_CNTL_PARADO) != GCN_CP_ME_CNTL_PARADO) s->erros_ordem++;
    if (ea) {
        if (s->escritos[p] && v == 0) s->erros_ordem++;     /* dos cargas seguidas */
        if (s->escritos[p]) s->versao[p] = v; else s->addr[p] = v;
    } else {
        s->escritos[p]++;
        s->soma[p] = s->soma[p] * 31u + v;
    }
}
static uint32_t soma_fw(const uint8_t *b, const gcn_fw_t *f)
{
    uint32_t s = 0;
    for (uint32_t i = 0; i < f->ucode_bytes / 4u; i++) {
        uint32_t v; memcpy(&v, b + f->ucode_desloc + 4u * i, 4);
        s = s * 31u + v;
    }
    return s;
}
static uint8_t *ler_arq(const char *dir, const char *nome, uint32_t *n)
{
    char c[512];
    snprintf(c, sizeof c, "%s/%s", dir, nome);
    FILE *f = fopen(c, "rb");
    if (!f) return NULL;
    uint8_t *b = malloc(1u << 20);
    *n = (uint32_t)fread(b, 1, 1u << 20, f);
    fclose(f);
    return b;
}

static void pm4_casos(const char *dir)
{
    uint32_t buf[64];
    gcn_pm4_t b;
    /* Cabeceras: PACKET3(op, n) = 3 << 30 | op << 8 | n << 16. */
    OK(GCN_PM4(0x79, 1) == 0xC0017900u && GCN_PM4_NOP_1 == GCN_PM4(0x10, 0x3FFF), "PACKET3 y el NOP de una palabra");
    /* La prueba del anillo: SET_UCONFIG_REG 1, SCRATCH_REG0 - 0xC000 = 0x40, 0xDEADBEEF. */
    gcn_pm4_iniciar(&b, buf, 64);
    OK(gcn_pm4_prova_scratch(&b, 0xDEADBEEFu) && b.n == 3 && buf[0] == 0xC0017900u && buf[1] == 0x40u && buf[2] == 0xDEADBEEFu,
       "prueba del anillo (gfx_v8_0_ring_test_ring)");
    /* Rangos: contexto, SH y uconfig; fuera de rango o cruzando el final, nada. */
    gcn_pm4_iniciar(&b, buf, 64);
    uint32_t v2[2] = { 1, 2 };
    OK(gcn_pm4_regs(&b, 0xA0D4u, v2, 2) && buf[0] == 0xC0026900u && buf[1] == 0xD4u, "SET_CONTEXT_REG de PA_SC_RASTER_CONFIG(_1)");
    OK(gcn_pm4_reg(&b, 0x2C48u, 7) && buf[4] == 0xC0017600u && buf[5] == 0x48u, "SET_SH_REG de SPI_SHADER_PGM_LO_VS");
    uint32_t n0 = b.n;
    OK(!gcn_pm4_reg(&b, 0x3040u, 1) && b.erro && b.n == n0, "CP_RB0_BASE no se pone por el anillo");
    gcn_pm4_iniciar(&b, buf, 64);
    OK(!gcn_pm4_regs(&b, 0xA3FFu, v2, 2) && b.n == 0, "SET_CONTEXT_REG que se sale del rango");
    /* El arranque: PREAMBLE BEGIN, CONTEXT_CONTROL, raster, PREAMBLE END, CLEAR_STATE, SET_BASE (gfx_v8_0_cp_gfx_start). */
    gcn_pm4_iniciar(&b, buf, 64);
    const uint32_t ini[] = { 0xC0004A00u, 0x20000000u, 0xC0012800u, 0x80000000u, 0x80000000u, 0xC0026900u, 0xD4u, 2u, 0u,
                             0xC0004A00u, 0x30000000u, 0xC0001200u, 0u, 0xC0021100u, 3u, 0x8000u, 0x8000u };
    OK(gcn_pm4_inicio_gfx(&b, 2, 0) && b.n == sizeof ini / 4 && memcmp(buf, ini, sizeof ini) == 0, "arranque del GFX (Carrizo: raster 2/0)");
    /* La valla (gfx_v8_0_ring_emit_fence_gfx sin interrupción, 32 bits). */
    gcn_pm4_iniciar(&b, buf, 64);
    OK(gcn_pm4_valla(&b, 0xFF00001230ull, 77) && b.n == 6 && buf[0] == 0xC0044700u &&
       buf[1] == (0x10000u | 0x20000u | 0x8000u | 0x14u | 0x500u) && buf[2] == 0x00001230u && buf[3] == (0xFFu | 1u << 29) &&
       buf[4] == 77 && buf[5] == 0, "EVENT_WRITE_EOP con CACHE_FLUSH_AND_INV_TS");
    OK(!gcn_pm4_valla(&b, 0x1002, 1), "valla sin alinear");
    /* WRITE_DATA, dibujo y relleno. */
    gcn_pm4_iniciar(&b, buf, 64);
    uint32_t d3[3] = { 9, 8, 7 };
    OK(gcn_pm4_escrever(&b, 0xF400000100ull, d3, 3) && b.n == 7 && buf[0] == 0xC0053700u && buf[1] == (5u << 8 | 1u << 20) &&
       buf[2] == 0x100u && buf[3] == 0xF4u && buf[6] == 7u, "WRITE_DATA a la memoria con confirmacion");
    gcn_pm4_iniciar(&b, buf, 64);
    OK(gcn_pm4_desenhar(&b, 3) && b.n == 7 && buf[0] == 0xC0002A00u && buf[2] == 0xC0002F00u && buf[3] == 1u &&
       buf[4] == 0xC0012D00u && buf[5] == 3u && buf[6] == 2u, "INDEX_TYPE, NUM_INSTANCES, DRAW_INDEX_AUTO");
    gcn_pm4_iniciar(&b, buf, 64);
    OK(gcn_pm4_nop(&b, 1) && gcn_pm4_nop(&b, 4) && b.n == 5 && buf[0] == GCN_PM4_NOP_1 && buf[1] == 0xC0021000u, "NOP de 1 y de 4");
    gcn_pm4_iniciar(&b, buf, 4);
    OK(!gcn_pm4_valla(&b, 0x1000, 1) && b.n == 0 && b.erro, "sin sitio: nada");
    /* RB0_CNTL de gfx_v8_0_cp_gfx_resume: anillo de 64 KB -> bufsz 13, blksz 11. */
    OK(gcn_cp_rb_cntl(65536) == (13u | 11u << 8 | 3u << 15 | 1u << 22) && gcn_cp_rb_cntl(4096) == (9u | 7u << 8 | 3u << 15 | 1u << 22) &&
       gcn_cp_rb_cntl(5000) == 0 && gcn_cp_rb_cntl(2048) == 0, "CP_RB0_CNTL");

    /* El microcódigo de verdad (linux-firmware 20241110). */
    static const char *nomes[4] = { "carrizo_pfp.bin", "carrizo_ce.bin", "carrizo_me.bin", "carrizo_rlc.bin" };
    static const uint32_t versoes[4] = { 225, 129, 151, 156 }, bytes[4] = { 16768, 8576, 16768, 12288 };
    uint8_t *arq[4];
    gcn_fw_t fw[4];
    char m[160];
    int presentes = 0;
    for (int i = 0; i < 4; i++) {
        uint32_t n = 0;
        arq[i] = dir ? ler_arq(dir, nomes[i], &n) : NULL;
        if (!arq[i]) continue;
        presentes++;
        bool ok = gcn_fw_analisar_gfx(arq[i], n, 8, i == 3, &fw[i], m, sizeof m);
        char rel[64];
        snprintf(rel, sizeof rel, "amdgpu/%s", nomes[i]);
        OK(ok && fw[i].versao == versoes[i] && fw[i].ucode_bytes == bytes[i] && fw[i].ucode_desloc == 256 &&
           gcn_fw_conhecido(rel, n, fw[i].crc32), "%s: %s (version %u, %u bytes)", nomes[i], ok ? "bien" : m, fw[i].versao, fw[i].ucode_bytes);
        if (i < 3) OK(fw[i].jt_tam == 0x60u, "%s: tabla de saltos de 0x60", nomes[i]);
        /* Con el lector del SDMA o el del otro tipo, no. */
        OK(!gcn_fw_analisar(arq[i], n, 3, &fw[i], m, sizeof m), "%s no pasa por microcodigo del SDMA", nomes[i]);
        gcn_fw_t x;
        OK(!gcn_fw_analisar_gfx(arq[i], n, 8, i != 3, &x, m, sizeof m), "%s no pasa con la cabecera del otro tipo", nomes[i]);
        OK(!gcn_fw_analisar_gfx(arq[i], n, 7, i == 3, &x, m, sizeof m), "%s no pasa como gfx7", nomes[i]);
        arq[i][100] ^= 1;
        OK(!gcn_fw_conhecido(rel, n, gcn_crc32(arq[i], n)), "%s estropeado: CRC distinto", nomes[i]);
        arq[i][100] ^= 1;
    }
    OK(presentes == 4, "los cuatro archivos en %s (%d)", dir ? dir : "(sin carpeta)", presentes);
    if (presentes == 4) {
        cp_sim_t s = { .me_cntl = 0, .rlc_cntl = 1 };
        gcn_cp_io_t io = { &s, cp_rd, cp_wr, NULL };
        gcn_cp_carregar(&io, &fw[0], arq[0], &fw[1], arq[1], &fw[2], arq[2]);
        OK(s.erros_ordem == 0 && (s.me_cntl & GCN_CP_ME_CNTL_PARADO) == GCN_CP_ME_CNTL_PARADO, "carga del CP con el CP parado y sin desorden");
        for (int i = 0; i < 3; i++)
            OK(s.addr[i] == 0 && s.escritos[i] == bytes[i] / 4u && s.versao[i] == versoes[i] && s.soma[i] == soma_fw(arq[i], &fw[i]),
               "%s: %u palabras por su puerto, version %u al final", nomes[i], s.escritos[i], s.versao[i]);
        OK(!gcn_cp_carregar_rlc(&io, &fw[3], arq[3]) && s.escritos[3] == 0, "RLC corriendo (F32): no se recarga");
        s.rlc_cntl = 0;
        OK(gcn_cp_carregar_rlc(&io, &fw[3], arq[3]) && s.escritos[3] == bytes[3] / 4u && s.versao[3] == versoes[3] &&
           s.soma[3] == soma_fw(arq[3], &fw[3]) && s.erros_ordem == 0, "RLC parado: se carga");
    }
    for (int i = 0; i < 4; i++) free(arq[i]);
}

int main(int argc, char **argv)
{
    gart_valores();
    gart_copias();
    smu_casos();
    isa_casos();
    pm4_casos(argc > 1 ? argv[1] : NULL);
    if (falhas) { printf("%d fallos\n", falhas); return 1; }
    printf("GART (valores, orden, entradas, copias por la tabla), SMU simulado (%d lineas de registro), ISA de GCN 3 frente a LLVM, "
           "PM4 y microcodigo del CP: todo bien\n", linhas);
    return 0;
}
