// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_gart.c - valores y orden de la GART de las APU GCN 1.2 (D618). Lógica pura (ver gcn_gart.h);
 * el código es propio, con los números de amdgpu (Linux 6.6, MIT/X11; docs/terceros.md). */
#include "gcn_gart.h"

#ifdef R600_ANFITRION
#include <stdio.h>
#define FORMATAR snprintf
#else
#include "console.h"
#define FORMATAR snformatar
#endif

/* Campos (gmc_8_1_sh_mask.h). */
#define L1_ENABLE          0x00000001u
#define L1_FRAGMENTOS      0x00000002u
#define L1_MODO_MASCARA    0x00000018u
#define L1_MODO_NAO_SIS    0x00000018u   /* SYSTEM_ACCESS_MODE = 3 */
#define L1_SEM_MAPA        0x00000020u   /* SYSTEM_APERTURE_UNMAPPED_ACCESS: a 0 */
#define L1_AVANCADO        0x00000040u   /* ENABLE_ADVANCED_DRIVER_MODEL */
#define L2_ENABLE          0x00000001u
#define L2_FRAGMENTOS      0x00000002u
#define L2_PTE_LRU         0x00000200u
#define L2_PDE0_LRU        0x00000400u
#define L2_PAGINA_SIS      0x00000800u   /* ENABLE_DEFAULT_PAGE_OUT_TO_SYSTEM_MEMORY */
#define L2_FILA_MASCARA    0x00038000u   /* EFFECTIVE_L2_QUEUE_SIZE (17:15) */
#define L2_FILA_7          0x00038000u
#define L2_CTX1_MASCARA    0x00180000u   /* CONTEXT1_IDENTITY_ACCESS_MODE (20:19) */
#define L2_CTX1_1          0x00080000u
#define L2C2_INV_L1        0x00000001u
#define L2C2_INV_L2        0x00000002u
#define L2C3_BANCO_MASCARA 0x0000003Fu
#define L2C3_BIGK_FRAG_MASCARA 0x000F8000u   /* L2_CACHE_BIGK_FRAGMENT_SIZE (19:15) */
#define L2C3_BIGK_ASSOC    0x00100000u
#define L2C4_TAP_CTX01     0x0003FFC0u   /* los VMC_TAP_CONTEXT0/1_PDE/PTE_REQUEST_PHYSICAL/SHARED/SNOOP (6-17) */
#define CTX_ENABLE         0x00000001u
#define CTX_PROFUNDIDADE   0x00000006u
#define CTX_FALHA_RANGO    0x00000010u   /* RANGE_PROTECTION_FAULT_ENABLE_DEFAULT */
#define FRAGMENTO_VI       9u            /* amdgpu_vm_adjust_size(adev, 64, 9, 1, 40): fragment_size = 9 */

uint64_t gcn_gart_pte(uint64_t fis, bool escrita)
{
    if (!fis || (fis & 0xFFFu) || (fis >> 40)) return 0;
    return fis | GCN_PTE_VALIDA | GCN_PTE_SISTEMA | GCN_PTE_SNOOP | GCN_PTE_LER | (escrita ? GCN_PTE_ESCREVER : 0u);
}

bool gcn_gart_planejar(const gcn_gart_regs_t *a, uint64_t vram_ini, uint64_t vram_fim, uint64_t tabela_mc, uint64_t padrao_mc,
                       uint64_t falha_fis, gcn_gart_regs_t *n, char *m, int nm)
{
    uint64_t gart_fim = GCN_GART_MC + (uint64_t)GCN_GART_PAGINAS * 4096u - 1u;
    if (vram_fim <= vram_ini || (vram_ini & 0xFFFFFFu) || (vram_fim >> 40)) {
        FORMATAR(m, (size_t)nm, "VRAM del MC que no vale (%x:%x-%x:%x)", (uint32_t)(vram_ini >> 32), (uint32_t)vram_ini,
                 (uint32_t)(vram_fim >> 32), (uint32_t)vram_fim);
        return false;
    }
    if (!(gart_fim < vram_ini || GCN_GART_MC > vram_fim)) {
        FORMATAR(m, (size_t)nm, "la GART (%x:%x) cae dentro de la VRAM del MC", (uint32_t)(GCN_GART_MC >> 32), (uint32_t)GCN_GART_MC);
        return false;
    }
    if ((tabela_mc & 0xFFFu) || tabela_mc < vram_ini || tabela_mc + GCN_GART_TABELA_BYTES - 1u > vram_fim) {
        FORMATAR(m, (size_t)nm, "la tabla (MC %x:%x) no cae alineada en la VRAM", (uint32_t)(tabela_mc >> 32), (uint32_t)tabela_mc);
        return false;
    }
    if ((padrao_mc & 0xFFFu) || padrao_mc < vram_ini || padrao_mc + 4095u > vram_fim) {
        FORMATAR(m, (size_t)nm, "la pagina por defecto de la apertura no cae en la VRAM");
        return false;
    }
    if (!gcn_gart_pte(falha_fis, false)) {
        FORMATAR(m, (size_t)nm, "la pagina de los fallos (%x:%x) no vale", (uint32_t)(falha_fis >> 32), (uint32_t)falha_fis);
        return false;
    }
    *n = *a;
    /* gmc_v8_0_mc_program: la apertura del sistema = la VRAM (en páginas de 4 KB). */
    n->aper_baixo = (uint32_t)(vram_ini >> 12);
    n->aper_alto = (uint32_t)(vram_fim >> 12);
    n->aper_padrao = (uint32_t)(padrao_mc >> 12);
    /* gmc_v8_0_gart_enable */
    n->l1_tlb = (a->l1_tlb & ~(L1_ENABLE | L1_FRAGMENTOS | L1_MODO_MASCARA | L1_SEM_MAPA | L1_AVANCADO)) |
                L1_ENABLE | L1_FRAGMENTOS | L1_MODO_NAO_SIS | L1_AVANCADO;
    n->l2_cntl = (a->l2_cntl & ~(L2_FILA_MASCARA | L2_CTX1_MASCARA)) | L2_ENABLE | L2_FRAGMENTOS | L2_PTE_LRU | L2_PDE0_LRU |
                 L2_FILA_7 | L2_CTX1_1 | L2_PAGINA_SIS;
    n->l2_cntl2 = a->l2_cntl2 | L2C2_INV_L1 | L2C2_INV_L2;
    n->l2_cntl3 = (a->l2_cntl3 & ~(L2C3_BANCO_MASCARA | L2C3_BIGK_FRAG_MASCARA)) | L2C3_BIGK_ASSOC | FRAGMENTO_VI |
                  (FRAGMENTO_VI << 15);
    n->l2_cntl4 = a->l2_cntl4 & ~L2C4_TAP_CTX01;
    n->pt_inicio = (uint32_t)(GCN_GART_MC >> 12);
    n->pt_fim = (uint32_t)(gart_fim >> 12);
    n->pt_base = (uint32_t)(tabela_mc >> 12);
    n->falha_padrao = (uint32_t)(falha_fis >> 12);
    n->ctx0_cntl2 = 0;
    n->ctx0_cntl = (a->ctx0_cntl & ~(CTX_ENABLE | CTX_PROFUNDIDADE | CTX_FALHA_RANGO)) | CTX_ENABLE | CTX_FALHA_RANGO;
    return true;
}

bool gcn_gart_agp_livre(uint32_t topo, uint32_t baixo)
{
    topo &= 0x3FFFFu; baixo &= 0x3FFFFu;
    if (baixo > topo) return true;   /* apertura vacía */
    uint64_t ini = (uint64_t)baixo << 22, fim = ((uint64_t)topo << 22) | 0x3FFFFFu;
    uint64_t g_ini = GCN_GART_MC, g_fim = GCN_GART_MC + (uint64_t)GCN_GART_PAGINAS * 4096u - 1u;
    return fim < g_ini || ini > g_fim;
}

int gcn_gart_seq_ligar(const gcn_gart_regs_t *r, uint32_t s[][2])
{
    int k = 0;
#define PAR(reg, v) do { s[k][0] = (reg); s[k][1] = (v); k++; } while (0)
    PAR(GCN_MC_APER_BAIXO, r->aper_baixo);
    PAR(GCN_MC_APER_ALTO, r->aper_alto);
    PAR(GCN_MC_APER_PADRAO, r->aper_padrao);
    PAR(GCN_MC_L1_TLB_CNTL, r->l1_tlb);
    PAR(GCN_VM_L2_CNTL, r->l2_cntl);
    PAR(GCN_VM_L2_CNTL2, r->l2_cntl2);
    PAR(GCN_VM_L2_CNTL3, r->l2_cntl3);
    PAR(GCN_VM_L2_CNTL4, r->l2_cntl4);
    PAR(GCN_VM_CTX0_PT_INICIO, r->pt_inicio);
    PAR(GCN_VM_CTX0_PT_FIM, r->pt_fim);
    PAR(GCN_VM_CTX0_PT_BASE, r->pt_base);
    PAR(GCN_VM_CTX0_FALHA_PAD, r->falha_padrao);
    PAR(GCN_VM_CONTEXT0_CNTL2, r->ctx0_cntl2);
    PAR(GCN_VM_CONTEXT0_CNTL, r->ctx0_cntl);
    return k;
}

int gcn_gart_seq_desligar(const gcn_gart_regs_t *a, uint32_t s[][2])
{
    int k = 0;
    PAR(GCN_VM_CONTEXT0_CNTL, a->ctx0_cntl);   /* primero, nadie más traduce por la tabla */
    PAR(GCN_VM_CONTEXT0_CNTL2, a->ctx0_cntl2);
    PAR(GCN_VM_CTX0_FALHA_PAD, a->falha_padrao);
    PAR(GCN_VM_CTX0_PT_BASE, a->pt_base);
    PAR(GCN_VM_CTX0_PT_FIM, a->pt_fim);
    PAR(GCN_VM_CTX0_PT_INICIO, a->pt_inicio);
    PAR(GCN_VM_L2_CNTL4, a->l2_cntl4);
    PAR(GCN_VM_L2_CNTL3, a->l2_cntl3);
    PAR(GCN_VM_L2_CNTL2, a->l2_cntl2);
    PAR(GCN_VM_L2_CNTL, a->l2_cntl);
    PAR(GCN_MC_L1_TLB_CNTL, a->l1_tlb);
    PAR(GCN_MC_APER_PADRAO, a->aper_padrao);
    PAR(GCN_MC_APER_ALTO, a->aper_alto);
    PAR(GCN_MC_APER_BAIXO, a->aper_baixo);
#undef PAR
    return k;
}
