// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_dma.c - lista de modelos GCN, paquetes del DMA de las Southern Islands,
 * comprobación de la pantalla (DCE 6) y relleno con CONSTANT_FILL (D360).
 * D608: cada modelo de GCN 1.1-1.2 lleva su familia (GCN_FAM_*), que dice a
 * acel_gcn_sdma.c qué microcódigo del SDMA cargar y cómo es su pantalla; las APU
 * (Kaveri, Kabini, Mullins, Carrizo, Stoney) entran en la lista.
 * Lógica pura: se prueba también en el PC (tests/gcn_dma_unidad.c y
 * tests/gcn_sdma_unidad.c). Ver gcn_dma.h. */
#include "gcn_dma.h"

#define S GCN_GEN_SI
#define C GCN_GEN_CIK
#define V GCN_GEN_VI
#define G GCN_GEN_GFX9
/* D608: familias (GCN_FAM_* de gcn_dma.h). */
#define BON GCN_FAM_BONAIRE
#define HAW GCN_FAM_HAWAII
#define KAV GCN_FAM_KAVERI
#define KAB GCN_FAM_KABINI
#define MUL GCN_FAM_MULLINS
#define TON GCN_FAM_TONGA
#define FIJ GCN_FAM_FIJI
#define CZ  GCN_FAM_CARRIZO
#define ST  GCN_FAM_STONEY
#define POL GCN_FAM_POLARIS
#define VGM GCN_FAM_VEGAM
#define VEG GCN_FAM_VEGA

/* Los modelos exactos, de drm_pciids.h (SI) y amdgpu_drv.c (el resto) de
 * Linux 6.6, sacados mecánicamente. No están (a propósito):
 *   - Hainan (0x666x) y Topaz/Iceland (0x690x): no tienen pantalla;
 *   - Raven y las APU posteriores (Vega integrada: firmware por el PSP);
 *   - 1002:684C (Pitcairn, FirePro): cae dentro del intervalo de la fila de
 *     Turks de acel2d.c (0x6840-0x6859, D286) y partir esa fila tocaría lo de
 *     la rama de Evergreen; queda en la CPU.
 * Las SI (generación 10) van por el DMA sin microcódigo (acel_gcn.c, D360).
 * D608: las de GCN 1.1-1.2 con familia de la lista de gcn_sdma.c (Bonaire,
 * Hawaii, Kaveri, Kabini, Mullins, Tonga, Fiji, Carrizo, Stoney) van por el
 * SDMA con su microcódigo (acel_gcn_sdma.c), con el número de controladores de
 * pantalla de dce_v8_0.c / dce_v10_0.c / dce_v11_0.c. Polaris, Vega M y Vega
 * están para que el log diga qué tarjeta es y por qué copia la CPU (v11). */
static const gcn_modelo_t modelos[] = {
    /* Tahiti (HD 7870 XT/7950/7970, R9 280/280X) */
    { 0x6780, S, 6, "Tahiti", 0 }, { 0x6784, S, 6, "Tahiti", 0 }, { 0x6788, S, 6, "Tahiti", 0 }, { 0x678A, S, 6, "Tahiti", 0 },
    { 0x6790, S, 6, "Tahiti", 0 }, { 0x6791, S, 6, "Tahiti", 0 }, { 0x6792, S, 6, "Tahiti", 0 }, { 0x6798, S, 6, "Tahiti", 0 },
    { 0x6799, S, 6, "Tahiti", 0 }, { 0x679A, S, 6, "Tahiti", 0 }, { 0x679B, S, 6, "Tahiti", 0 }, { 0x679E, S, 6, "Tahiti", 0 },
    { 0x679F, S, 6, "Tahiti", 0 },
    /* Pitcairn (HD 7850/7870, R7 265, R9 270/270X/370) */
    { 0x6800, S, 6, "Pitcairn (Mobility)", 0 }, { 0x6801, S, 6, "Pitcairn (Mobility)", 0 }, { 0x6802, S, 6, "Pitcairn (Mobility)", 0 }, { 0x6806, S, 6, "Pitcairn", 0 },
    { 0x6808, S, 6, "Pitcairn", 0 }, { 0x6809, S, 6, "Pitcairn", 0 }, { 0x6810, S, 6, "Pitcairn", 0 }, { 0x6811, S, 6, "Pitcairn", 0 },
    { 0x6816, S, 6, "Pitcairn", 0 }, { 0x6817, S, 6, "Pitcairn", 0 }, { 0x6818, S, 6, "Pitcairn", 0 }, { 0x6819, S, 6, "Pitcairn", 0 },
    /* Cape Verde (HD 7730-7770, R7 250X, HD 7700M/8800M) */
    { 0x6820, S, 6, "Cape Verde (Mobility)", 0 }, { 0x6821, S, 6, "Cape Verde (Mobility)", 0 }, { 0x6822, S, 6, "Cape Verde (Mobility)", 0 }, { 0x6823, S, 6, "Cape Verde (Mobility)", 0 },
    { 0x6824, S, 6, "Cape Verde (Mobility)", 0 }, { 0x6825, S, 6, "Cape Verde (Mobility)", 0 }, { 0x6826, S, 6, "Cape Verde (Mobility)", 0 }, { 0x6827, S, 6, "Cape Verde (Mobility)", 0 },
    { 0x6828, S, 6, "Cape Verde", 0 }, { 0x6829, S, 6, "Cape Verde", 0 }, { 0x682A, S, 6, "Cape Verde (Mobility)", 0 }, { 0x682B, S, 6, "Cape Verde (Mobility)", 0 },
    { 0x682C, S, 6, "Cape Verde", 0 }, { 0x682D, S, 6, "Cape Verde (Mobility)", 0 }, { 0x682F, S, 6, "Cape Verde (Mobility)", 0 }, { 0x6830, S, 6, "Cape Verde (Mobility)", 0 },
    { 0x6831, S, 6, "Cape Verde (Mobility)", 0 }, { 0x6835, S, 6, "Cape Verde", 0 }, { 0x6837, S, 6, "Cape Verde", 0 }, { 0x6838, S, 6, "Cape Verde", 0 },
    { 0x6839, S, 6, "Cape Verde", 0 }, { 0x683B, S, 6, "Cape Verde", 0 }, { 0x683D, S, 6, "Cape Verde", 0 }, { 0x683F, S, 6, "Cape Verde", 0 },
    /* Oland (GCN 1.0: R7 240/250, HD 8570, R5 M2xx) */
    { 0x6600, S, 2, "Oland (Mobility)", 0 }, { 0x6601, S, 2, "Oland (Mobility)", 0 }, { 0x6602, S, 2, "Oland (Mobility)", 0 }, { 0x6603, S, 2, "Oland (Mobility)", 0 },
    { 0x6604, S, 2, "Oland (Mobility)", 0 }, { 0x6605, S, 2, "Oland (Mobility)", 0 }, { 0x6606, S, 2, "Oland (Mobility)", 0 }, { 0x6607, S, 2, "Oland (Mobility)", 0 },
    { 0x6608, S, 2, "Oland", 0 }, { 0x6610, S, 2, "Oland", 0 }, { 0x6611, S, 2, "Oland", 0 }, { 0x6613, S, 2, "Oland", 0 },
    { 0x6617, S, 2, "Oland (Mobility)", 0 }, { 0x6620, S, 2, "Oland (Mobility)", 0 }, { 0x6621, S, 2, "Oland (Mobility)", 0 }, { 0x6623, S, 2, "Oland (Mobility)", 0 },
    { 0x6631, S, 2, "Oland", 0 },
    /* Bonaire (HD 7790, R7 260/260X/360) */
    { 0x6640, C, 6, "Bonaire", BON }, { 0x6641, C, 6, "Bonaire", BON }, { 0x6646, C, 6, "Bonaire", BON }, { 0x6647, C, 6, "Bonaire", BON },
    { 0x6649, C, 6, "Bonaire", BON }, { 0x6650, C, 6, "Bonaire", BON }, { 0x6651, C, 6, "Bonaire", BON }, { 0x6658, C, 6, "Bonaire", BON },
    { 0x665C, C, 6, "Bonaire", BON }, { 0x665D, C, 6, "Bonaire", BON }, { 0x665F, C, 6, "Bonaire", BON },
    /* Hawaii (R9 290/290X/390/390X) */
    { 0x67A0, C, 6, "Hawaii", HAW }, { 0x67A1, C, 6, "Hawaii", HAW }, { 0x67A2, C, 6, "Hawaii", HAW }, { 0x67A8, C, 6, "Hawaii", HAW },
    { 0x67A9, C, 6, "Hawaii", HAW }, { 0x67AA, C, 6, "Hawaii", HAW }, { 0x67B0, C, 6, "Hawaii", HAW }, { 0x67B1, C, 6, "Hawaii", HAW },
    { 0x67B8, C, 6, "Hawaii", HAW }, { 0x67B9, C, 6, "Hawaii", HAW }, { 0x67BA, C, 6, "Hawaii", HAW }, { 0x67BE, C, 6, "Hawaii", HAW },
    /* D608: APU de GCN 1.1 (Kaveri: A10/A8-7000; Kabini: Athlon/Sempron AM1, E1/E2-2000/3000; Mullins: A4/A6/E1-6000
     * Micro), con la «VRAM» robada de la RAM del PC; controladores de dce_v8_0.c (Kaveri 4, Kabini/Mullins 2). */
    { 0x1304, C, 4, "Kaveri", KAV }, { 0x1305, C, 4, "Kaveri", KAV }, { 0x1306, C, 4, "Kaveri", KAV }, { 0x1307, C, 4, "Kaveri", KAV },
    { 0x1309, C, 4, "Kaveri", KAV }, { 0x130A, C, 4, "Kaveri", KAV }, { 0x130B, C, 4, "Kaveri", KAV }, { 0x130C, C, 4, "Kaveri", KAV },
    { 0x130D, C, 4, "Kaveri", KAV }, { 0x130E, C, 4, "Kaveri", KAV }, { 0x130F, C, 4, "Kaveri", KAV }, { 0x1310, C, 4, "Kaveri", KAV },
    { 0x1311, C, 4, "Kaveri", KAV }, { 0x1312, C, 4, "Kaveri", KAV }, { 0x1313, C, 4, "Kaveri", KAV }, { 0x1315, C, 4, "Kaveri", KAV },
    { 0x1316, C, 4, "Kaveri", KAV }, { 0x1317, C, 4, "Kaveri", KAV }, { 0x1318, C, 4, "Kaveri", KAV }, { 0x131B, C, 4, "Kaveri", KAV },
    { 0x131C, C, 4, "Kaveri", KAV }, { 0x131D, C, 4, "Kaveri", KAV },
    { 0x9830, C, 2, "Kabini", KAB }, { 0x9831, C, 2, "Kabini", KAB }, { 0x9832, C, 2, "Kabini", KAB }, { 0x9833, C, 2, "Kabini", KAB },
    { 0x9834, C, 2, "Kabini", KAB }, { 0x9835, C, 2, "Kabini", KAB }, { 0x9836, C, 2, "Kabini", KAB }, { 0x9837, C, 2, "Kabini", KAB },
    { 0x9838, C, 2, "Kabini", KAB }, { 0x9839, C, 2, "Kabini", KAB }, { 0x983A, C, 2, "Kabini", KAB }, { 0x983B, C, 2, "Kabini", KAB },
    { 0x983C, C, 2, "Kabini", KAB }, { 0x983D, C, 2, "Kabini", KAB }, { 0x983E, C, 2, "Kabini", KAB }, { 0x983F, C, 2, "Kabini", KAB },
    { 0x9850, C, 2, "Mullins", MUL }, { 0x9851, C, 2, "Mullins", MUL }, { 0x9852, C, 2, "Mullins", MUL }, { 0x9853, C, 2, "Mullins", MUL },
    { 0x9854, C, 2, "Mullins", MUL }, { 0x9855, C, 2, "Mullins", MUL }, { 0x9856, C, 2, "Mullins", MUL }, { 0x9857, C, 2, "Mullins", MUL },
    { 0x9858, C, 2, "Mullins", MUL }, { 0x9859, C, 2, "Mullins", MUL }, { 0x985A, C, 2, "Mullins", MUL }, { 0x985B, C, 2, "Mullins", MUL },
    { 0x985C, C, 2, "Mullins", MUL }, { 0x985D, C, 2, "Mullins", MUL }, { 0x985E, C, 2, "Mullins", MUL }, { 0x985F, C, 2, "Mullins", MUL },
    /* D608: APU de GCN 1.2 (Carrizo: A6/A8/A10/FX-8000 y PRO A8-8600B; Stoney: A4/A6/A9-9000, E2-9000), DCE 11
     * (Carrizo 3 controladores, Stoney 2) y SDMA v3. */
    { 0x9870, V, 3, "Carrizo", CZ }, { 0x9874, V, 3, "Carrizo", CZ }, { 0x9875, V, 3, "Carrizo", CZ }, { 0x9876, V, 3, "Carrizo", CZ },
    { 0x9877, V, 3, "Carrizo", CZ },
    { 0x98E4, V, 2, "Stoney", ST },
    /* Tonga (R9 285/380/380X) */
    { 0x6920, V, 6, "Tonga", TON }, { 0x6921, V, 6, "Tonga", TON }, { 0x6928, V, 6, "Tonga", TON }, { 0x6929, V, 6, "Tonga", TON },
    { 0x692B, V, 6, "Tonga", TON }, { 0x692F, V, 6, "Tonga", TON }, { 0x6930, V, 6, "Tonga", TON }, { 0x6938, V, 6, "Tonga", TON },
    { 0x6939, V, 6, "Tonga", TON },
    /* Fiji (R9 Fury/Nano) */
    { 0x7300, V, 6, "Fiji", FIJ }, { 0x730F, V, 6, "Fiji", FIJ },
    /* Polaris 10 (RX 470/480/570/580) */
    { 0x67C0, V, 0, "Polaris 10", POL }, { 0x67C1, V, 0, "Polaris 10", POL }, { 0x67C2, V, 0, "Polaris 10", POL }, { 0x67C4, V, 0, "Polaris 10", POL },
    { 0x67C7, V, 0, "Polaris 10", POL }, { 0x67C8, V, 0, "Polaris 10", POL }, { 0x67C9, V, 0, "Polaris 10", POL }, { 0x67CA, V, 0, "Polaris 10", POL },
    { 0x67CC, V, 0, "Polaris 10", POL }, { 0x67CF, V, 0, "Polaris 10", POL }, { 0x67D0, V, 0, "Polaris 10", POL }, { 0x67DF, V, 0, "Polaris 10", POL },
    { 0x6FDF, V, 0, "Polaris 10", POL },
    /* Polaris 11 (RX 460/560) */
    { 0x67E0, V, 0, "Polaris 11", POL }, { 0x67E1, V, 0, "Polaris 11", POL }, { 0x67E3, V, 0, "Polaris 11", POL }, { 0x67E7, V, 0, "Polaris 11", POL },
    { 0x67E8, V, 0, "Polaris 11", POL }, { 0x67E9, V, 0, "Polaris 11", POL }, { 0x67EB, V, 0, "Polaris 11", POL }, { 0x67EF, V, 0, "Polaris 11", POL },
    { 0x67FF, V, 0, "Polaris 11", POL },
    /* Polaris 12 (RX 540/550) */
    { 0x6980, V, 0, "Polaris 12", POL }, { 0x6981, V, 0, "Polaris 12", POL }, { 0x6985, V, 0, "Polaris 12", POL }, { 0x6986, V, 0, "Polaris 12", POL },
    { 0x6987, V, 0, "Polaris 12", POL }, { 0x6995, V, 0, "Polaris 12", POL }, { 0x6997, V, 0, "Polaris 12", POL }, { 0x699F, V, 0, "Polaris 12", POL },
    /* Vega M (Kaby Lake G) */
    { 0x694C, V, 0, "Vega M", VGM }, { 0x694E, V, 0, "Vega M", VGM }, { 0x694F, V, 0, "Vega M", VGM },
    /* Vega 10 (RX Vega 56/64) */
    { 0x6860, G, 0, "Vega 10", VEG }, { 0x6861, G, 0, "Vega 10", VEG }, { 0x6862, G, 0, "Vega 10", VEG }, { 0x6863, G, 0, "Vega 10", VEG },
    { 0x6864, G, 0, "Vega 10", VEG }, { 0x6867, G, 0, "Vega 10", VEG }, { 0x6868, G, 0, "Vega 10", VEG }, { 0x6869, G, 0, "Vega 10", VEG },
    { 0x686A, G, 0, "Vega 10", VEG }, { 0x686B, G, 0, "Vega 10", VEG }, { 0x686C, G, 0, "Vega 10", VEG }, { 0x686D, G, 0, "Vega 10", VEG },
    { 0x686E, G, 0, "Vega 10", VEG }, { 0x686F, G, 0, "Vega 10", VEG }, { 0x687F, G, 0, "Vega 10", VEG },
    /* Vega 12 (Pro Vega 20) */
    { 0x69A0, G, 0, "Vega 12", VEG }, { 0x69A1, G, 0, "Vega 12", VEG }, { 0x69A2, G, 0, "Vega 12", VEG }, { 0x69A3, G, 0, "Vega 12", VEG },
    { 0x69AF, G, 0, "Vega 12", VEG },
    /* Vega 20 (Radeon VII) */
    { 0x66A0, G, 0, "Vega 20", VEG }, { 0x66A1, G, 0, "Vega 20", VEG }, { 0x66A2, G, 0, "Vega 20", VEG }, { 0x66A3, G, 0, "Vega 20", VEG },
    { 0x66A4, G, 0, "Vega 20", VEG }, { 0x66A7, G, 0, "Vega 20", VEG }, { 0x66AF, G, 0, "Vega 20", VEG },
};
#undef S
#undef C
#undef V
#undef G
#undef BON
#undef HAW
#undef KAV
#undef KAB
#undef MUL
#undef TON
#undef FIJ
#undef CZ
#undef ST
#undef POL
#undef VGM
#undef VEG
#define N_MODELOS (int)(sizeof modelos / sizeof modelos[0])

const gcn_modelo_t *gcn_modelo(uint16_t id)
{
    for (int i = 0; i < N_MODELOS; i++)
        if (modelos[i].id == id) return &modelos[i];
    return NULL;
}

int gcn_n_modelos(void) { return N_MODELOS; }
const gcn_modelo_t *gcn_modelo_n(int i) { return i >= 0 && i < N_MODELOS ? &modelos[i] : NULL; }

const char *gcn_nome_geracao(int gen)
{
    switch (gen) {
    case GCN_GEN_SI:   return "GCN 1.0 (Southern Islands)";
    case GCN_GEN_CIK:  return "GCN 1.1 (Sea Islands)";
    case GCN_GEN_VI:   return "GCN 1.2-4 (Volcanic Islands/Polaris)";
    case GCN_GEN_GFX9: return "GCN 5 (Vega)";
    default:           return "?";
    }
}

/* Cortos: van dentro del motivo de infopc (m[96] de la capa común). D608: GCN 1.1 y las
 * GCN 1.2 de la lista del SDMA van por acel_gcn_sdma.c; aquí solo llegan Polaris, Vega M y
 * Vega (generaciones 12 y 13 en el driver de la D360). */
const char *gcn_por_que_nao(int gen)
{
    switch (gen) {
    case GCN_GEN_CIK:  return "GCN 1.1: va por el SDMA (acel_gcn_sdma, D608)";
    case GCN_GEN_VI:   return "Polaris/Vega M: el 2D por la GPU queda para la v11 (D608)";
    case GCN_GEN_GFX9: return "Vega: el firmware lo carga el PSP, firmado (D360)";
    default:           return NULL;
    }
}

int si_pkt_copiar(uint32_t *p, uint32_t dst, uint32_t src, uint32_t bytes, uint8_t alto)
{
    if (bytes == 0 || bytes > SI_DMA_MAX_BYTES) return 0;
    p[0] = SI_DMA_CABECA(SI_DMA_COPIAR, 1, bytes);   /* b = 1: copia lineal con la cuenta en bytes */
    p[1] = dst;
    p[2] = src;
    p[3] = alto;                   /* bits 39:32 del destino */
    p[4] = alto;                   /* y los del origen */
    return SI_PKT_COPIAR_DW;
}

int si_pkt_encher(uint32_t *p, uint32_t dst, uint32_t valor, uint32_t bytes, uint8_t alto)
{
    if (bytes == 0 || bytes > SI_DMA_MAX_BYTES || (bytes & 3) || (dst & 3)) return 0;
    p[0] = SI_DMA_CABECA(SI_DMA_ENCHER, 0, bytes / 4);   /* la cuenta en palabras */
    p[1] = dst;
    p[2] = valor;
    p[3] = (uint32_t)alto << 16;   /* así lo pone amdgpu (si_dma_emit_fill_buffer) */
    return SI_PKT_ENCHER_DW;
}

int si_pkt_escrever(uint32_t *p, uint32_t dst, uint32_t valor, uint8_t alto)
{
    p[0] = SI_DMA_CABECA(SI_DMA_ESCREVER, 0, 1);
    p[1] = dst & 0xFFFFFFFCu;
    p[2] = alto;
    p[3] = valor;
    return 4;
}

int si_pkt_valla(uint32_t *p, uint32_t dst, uint32_t valor, uint8_t alto)
{
    p[0] = SI_DMA_CABECA(SI_DMA_VALLA, 0, 0);
    p[1] = dst & 0xFFFFFFFCu;
    p[2] = alto;
    p[3] = valor;
    return 4;
}

/* Los de EVERGREEN_CRTCn_REGISTER_OFFSET (si.c los usa tal cual en DCE 6). */
uint32_t gcn_crtc_desloc(int n)
{
    static const uint32_t d[GCN_MAX_CRTC] = { 0x0000, 0x0C00, 0x9800, 0xA400, 0xB000, 0xBC00 };
    return n >= 0 && n < GCN_MAX_CRTC ? d[n] : 0;
}

bool gcn_crtc_mostra(const gcn_crtc_t *c, uint64_t mc_tela, uint32_t pitch_px)
{
    if (!(c->crtc_control & 1) || !(c->grph_enable & 1)) return false;
    uint32_t gc = c->grph_control;
    if ((gc & 3) != 2) return false;               /* 32 bits */
    if ((gc >> 8) & 7) return false;               /* ARGB8888 */
    if (((gc >> 20) & 7) > 1) return false;        /* lineal (general o alineado) */
    if (c->pitch != pitch_px || c->off_x || c->off_y) return false;
    if (mc_tela & 0xFFu) return false;             /* la superficie va en múltiplos de 256 bytes */
    if (mc_tela >> 40) return false;
    uint64_t sup = ((uint64_t)(c->superficie_alta & 0xFFu) << 32) | (c->superficie & 0xFFFFFF00u);
    return sup == mc_tela;
}

uint64_t gcn_memsize_bytes(uint32_t reg)
{
    if (reg == 0 || reg > 65536u) return 0;
    return (uint64_t)reg << 20;
}

static bool encher_linear(const gcn_saida_encher_t *s, uint32_t dst, uint32_t bytes, uint32_t cor)
{
    while (bytes) {
        uint32_t k = bytes > SI_DMA_MAX_BYTES ? SI_DMA_MAX_BYTES : bytes;
        if (!s->encher(s->ctx, dst, k, cor)) return false;
        dst += k;
        bytes -= k;
    }
    return true;
}

bool gcn_preencher_ret(const r600_geo_t *g, const gcn_saida_encher_t *s, int x, int y, int l, int a, uint32_t cor)
{
    if (l <= 0 || a <= 0) return true;
    uint32_t fila = (uint32_t)l * 4u;
    uint32_t ini = g->mc_tela + (uint32_t)y * g->pitch + (uint32_t)x * 4u;
    if (x == 0 && fila == g->pitch)                 /* filas contiguas: un bloque */
        return encher_linear(s, ini, fila * (uint32_t)a, cor);
    for (int j = 0; j < a; j++)
        if (!encher_linear(s, ini + (uint32_t)j * g->pitch, fila, cor)) return false;
    return true;
}
