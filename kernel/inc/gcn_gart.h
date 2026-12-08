// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_gart.h - la GART (VMID 0 con tabla de páginas) de las APU GCN 1.2 (Carrizo, Stoney) para
 * que el SDMA lea y escriba la RAM del sistema (D618, v8.5.9r3a).
 *
 * Lógica pura, sin registros ni memoria: qué valores lleva cada registro del MC y en qué orden se
 * escriben al encender y al apagar, y cómo es una entrada de la tabla. La usa el driver
 * (kernel/dispositivos/acel_gcn_sdma.c) y se compila también en el PC (tests/gcn3d_unidad.c, h616).
 *
 * Lo que dicen las referencias (amdgpu de Linux 6.6, licencia MIT/X11 de AMD: gmc_v8_0.c
 * gmc_v8_0_mc_program y gmc_v8_0_gart_enable/_disable, amdgpu_gmc.c amdgpu_gmc_gart_location,
 * amdgpu_vm.h AMDGPU_PTE_*, gmc_8_1_d.h y gmc_8_1_sh_mask.h):
 *   - la GART es el contexto 0 de la memoria virtual con una tabla plana (PAGE_TABLE_DEPTH 0) de
 *     entradas de 64 bits en la «VRAM» (aquí, memoria robada), entre PAGE_TABLE_START y _END (en
 *     páginas de 4 KB); lo de fuera del rango da un fallo que va a la dirección por defecto;
 *   - la «VRAM» queda fuera de la traducción con la apertura del sistema (MC_VM_SYSTEM_APERTURE_*
 *     = el rango de MC_VM_FB_LOCATION) y SYSTEM_ACCESS_MODE = 3 («lo que no está en la apertura,
 *     por la tabla»): la pantalla, el anillo y la tabla siguen siendo direcciones físicas del MC;
 *   - en el 745 G3 la BIOS deja L1_TLB_CNTL 0x503 (modo 0), la apertura a 0 y el contexto 0
 *     apagado (VM_CONTEXT0_CNTL 0xFFFED8): todo eso se guarda y se deja como estaba al soltar;
 *   - amdgpu pone la GART al final del espacio de 40 bits alineada a 4 GB (con la VRAM en
 *     0xF4_0000_0000: 0xFF_0000_0000); aquí lo mismo, 64 MB;
 *   - la entrada: VALID (bit 0), SYSTEM (1), SNOOPED (2, coherente con la caché de la CPU),
 *     READABLE (5), WRITEABLE (6) y la dirección física en 39:12. Sin WRITEABLE el motor no puede
 *     escribir: un fallo de protección va a la página por defecto. */
#ifndef SAGUI_GCN_GART_H
#define SAGUI_GCN_GART_H

#ifdef R600_ANFITRION
#include <stdbool.h>
#include <stdint.h>
#else
#include "tipos.h"
#endif

#define GCN_GART_MC            0xFF00000000ull   /* donde la pone amdgpu_gmc_gart_location en el 745 G3 */
#define GCN_GART_PAGINAS       16384u            /* 64 MB */
#define GCN_GART_TABELA_BYTES  (GCN_GART_PAGINAS * 8u)   /* 128 KB */
#define GCN_GART_REGIAO_PAG    4096u             /* 16 MB por región: 0 el búfer de atrás, 1 la autoprueba, 2 la vuelta */
#define GCN_GART_REGIOES       3
#define GCN_GART_REGIAO_MC(r)  (GCN_GART_MC + (uint64_t)(r) * GCN_GART_REGIAO_PAG * 4096u)

/* Entradas (AMDGPU_PTE_*). */
#define GCN_PTE_VALIDA         (1u << 0)
#define GCN_PTE_SISTEMA        (1u << 1)
#define GCN_PTE_SNOOP          (1u << 2)
#define GCN_PTE_LER            (1u << 5)
#define GCN_PTE_ESCREVER       (1u << 6)
/* Una página de la RAM del sistema (física de hasta 40 bits, alineada a 4 KB): coherente, legible y, si
 * «escrita», con escritura. 0 si la dirección no vale (el driver no la apunta). */
uint64_t gcn_gart_pte(uint64_t fis, bool escrita);

/* Registros del MC que toca la GART (gmc_8_1_d.h, en bytes). */
#define GCN_VM_L2_CNTL         0x1400u
#define GCN_VM_L2_CNTL2        0x1404u
#define GCN_VM_L2_CNTL3        0x1408u
#define GCN_VM_L2_STATUS       0x140Cu   /* solo se lee */
#define GCN_VM_CONTEXT0_CNTL   0x1410u
#define GCN_VM_CONTEXT1_CNTL   0x1414u   /* solo se lee (el contexto 1 no se usa) */
#define GCN_VM_CONTEXT0_CNTL2  0x1430u
#define GCN_VM_INVALIDATE_REQ  0x1478u
#define GCN_VM_INVALIDATE_RESP 0x147Cu
#define GCN_VM_CTX0_FALHA_EST  0x14D8u   /* VM_CONTEXT0_PROTECTION_FAULT_STATUS, solo se lee */
#define GCN_VM_CTX0_FALHA_END  0x14F8u   /* VM_CONTEXT0_PROTECTION_FAULT_ADDR, solo se lee */
#define GCN_VM_CTX0_FALHA_PAD  0x1518u   /* VM_CONTEXT0_PROTECTION_FAULT_DEFAULT_ADDR */
#define GCN_VM_CTX0_PT_BASE    0x153Cu
#define GCN_VM_CTX0_PT_INICIO  0x155Cu
#define GCN_VM_CTX0_PT_FIM     0x157Cu
#define GCN_VM_L2_CNTL4        0x15E0u
#define GCN_MC_AGP_TOPO        0x2028u   /* solo para el log */
#define GCN_MC_AGP_BAIXO       0x202Cu
#define GCN_MC_AGP_BASE        0x2030u
#define GCN_MC_APER_BAIXO      0x2034u
#define GCN_MC_APER_ALTO       0x2038u
#define GCN_MC_APER_PADRAO     0x203Cu
#define GCN_MC_L1_TLB_CNTL     0x2064u

/* Lo que se escribe (o se escribió): un valor por registro. */
typedef struct {
    uint32_t aper_baixo, aper_alto, aper_padrao;
    uint32_t l1_tlb;
    uint32_t l2_cntl, l2_cntl2, l2_cntl3, l2_cntl4;
    uint32_t pt_inicio, pt_fim, pt_base, falha_padrao;
    uint32_t ctx0_cntl2, ctx0_cntl;
} gcn_gart_regs_t;

/* Los valores de amdgpu (gmc_v8_0_mc_program para la apertura y gmc_v8_0_gart_enable) a partir de los que
 * había: la VRAM del MC [vram_ini, vram_fim], la tabla en «tabela_mc» (dentro de la VRAM, alineada a 4 KB),
 * una página de la VRAM para lo que cae en la apertura sin nada («padrao_mc») y una página de la RAM para
 * los fallos («falha_fis»). false + motivo si algo no cuadra (la tabla fuera de la VRAM, la GART dentro...). */
bool gcn_gart_planejar(const gcn_gart_regs_t *antes, uint64_t vram_ini, uint64_t vram_fim, uint64_t tabela_mc,
                       uint64_t padrao_mc, uint64_t falha_fis, gcn_gart_regs_t *novo, char *motivo, int nm);

/* Revisión: ¿la apertura AGP que dejó la BIOS (MC_VM_AGP_TOP/BOT, 18 bits en unidades de 4 MB) cae encima de la GART?
 * amdgpu la apaga en gmc_v8_0_mc_program (TOP = BOT = 0x0FFFFFFF: 4 MB al final de los 40 bits); aquí no se toca, así que
 * si pisara la GART las lecturas del SDMA irían por la AGP y no por la tabla: entonces no se enciende. true = libre. */
bool gcn_gart_agp_livre(uint32_t agp_topo, uint32_t agp_baixo);

/* El orden de escritura: al encender, la apertura, la TLB L1, la L2, la tabla y por último el contexto 0
 * (como amdgpu); al apagar, primero el contexto 0 y el resto al revés. Devuelve cuántos pares (registro,
 * valor) ha dejado en «seq» (como mucho GCN_GART_SEQ_MAX). */
#define GCN_GART_SEQ_MAX 16
int gcn_gart_seq_ligar(const gcn_gart_regs_t *r, uint32_t seq[][2]);
int gcn_gart_seq_desligar(const gcn_gart_regs_t *antes, uint32_t seq[][2]);

#endif
