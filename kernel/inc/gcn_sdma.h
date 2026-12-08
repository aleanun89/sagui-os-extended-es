// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_sdma.h - lo propio del 2D por el SDMA de las Radeon GCN 1.1 y 1.2 (D608):
 * las familias (qué microcódigo, qué pantalla, APU o dedicada), el análisis de la
 * cabecera del microcódigo de linux-firmware (amdgpu_firmware_header), los
 * paquetes del SDMA v2 (CIK) y v3 (VI) y los controladores de pantalla de DCE 8,
 * 10 y 11.
 *
 * Es lógica pura, sin registros ni memoria de vídeo: la usa el driver
 * (kernel/dispositivos/acel_gcn_sdma.c) y se compila también en el PC para la
 * prueba de unidad (tests/gcn_sdma_unidad.c, con -DR600_ANFITRION), que lleva
 * además un SDMA de software que ejecuta los paquetes sobre un búfer.
 *
 * Lo que dicen las referencias (Linux 6.6 amdgpu, licencia MIT/X11 de AMD:
 * cik_sdma.c, sdma_v3_0.c, cikd.h, vid.h, tonga_sdma_pkt_open.h, amdgpu_ucode.h,
 * oss_2_0_d.h, oss_3_0_d.h, dce_8_0_d.h, dce_11_0_d.h; y sdma_v3_0.c de Linux
 * 4.13, que aún cargaba el microcódigo de VI sin el SMU con fw_load_type=0):
 *   - cabecera de paquete SDMA_PACKET(op, sub_op, extra) = extra << 16 |
 *     sub_op << 8 | op, la misma en v2 y v3;
 *   - COPY lineal (op 1, sub 0): cabecera, bytes, 0 (sin cambio de orden),
 *     origen bajo/alto, destino bajo/alto: 7 palabras. Como mucho 0x1FFFFF bytes
 *     en CIK y 0x3FFFE0 en VI (copy_max_bytes): aquí 0x1FFFE0 para las dos;
 *   - CONSTANT_FILL (op 11): cabecera, destino bajo/alto, valor, bytes: 5
 *     palabras. El campo FILLSIZE (bits 31:30) es 0 = bytes y 2 = palabras de 32
 *     bits (cikd.h SDMA_CONSTANT_FILL_EXTRA_SIZE); amdgpu solo borra a 0 y lo
 *     deja en 0; aquí va con 2 (lo que usa Mesa, «dword copy», para valores de 32
 *     bits) y el driver lo prueba al encender;
 *   - WRITE lineal (op 2, sub 0): cabecera, destino bajo/alto, cuenta (1),
 *     valor: 5 palabras (la prueba del anillo de cik_sdma.c y sdma_v3_0.c);
 *   - FENCE (op 5): cabecera, destino bajo/alto, valor: 4 palabras;
 *   - NOP = 0; el anillo se rellena con NOP hasta 16 palabras (align_mask 0xf). */
#ifndef SAGUI_GCN_SDMA_H
#define SAGUI_GCN_SDMA_H

#include "gcn_dma.h"

/* Una familia con 2D por el SDMA. */
typedef struct {
    uint8_t     fam;        /* GCN_FAM_* */
    uint8_t     gen;        /* GCN_GEN_CIK o GCN_GEN_VI */
    uint8_t     dce;        /* 8 (CIK), 10 (Tonga, Fiji) u 11 (Carrizo, Stoney) */
    uint8_t     ip_sdma;    /* versión mayor del IP del SDMA en la cabecera del microcódigo: 2 (CIK) o 3 (VI) */
    bool        apu;        /* la «VRAM» es memoria robada (stolen) de la RAM del PC */
    bool        dourado_cz; /* los valores «golden» de Carrizo (cz_golden_settings_a11) */
    const char *nome;       /* "Carrizo" */
    const char *fw;         /* ruta del microcódigo del SDMA 0 dentro de /lib/firmware */
} gcn_sdma_familia_t;

const gcn_sdma_familia_t *gcn_sdma_familia(int fam);     /* NULL si la familia no va por el SDMA */
const gcn_sdma_familia_t *gcn_sdma_do_modelo(uint16_t id); /* lo mismo desde el modelo PCI (lista exacta de gcn_dma.c) */

/* Controladores de pantalla: DCE 8 tiene los desplazamientos de Evergreen (cikd.h CRTCn_REGISTER_OFFSET);
 * DCE 10 y 11 los de vid.h. Los registros GRPH_*, CUR_* y CRTC_CONTROL del controlador 0 están en las mismas
 * direcciones que en DCE 6 (dce_8_0_d.h, dce_11_0_d.h). */
#define GCN_SDMA_MAX_CRTC 7
uint32_t gcn_sdma_crtc_desloc(int dce, int n);
/* Como gcn_crtc_mostra (DCE 6), con el modo de mosaico de 4 bits de DCE 8 en adelante (GRPH_ARRAY_MODE 23:20). */
bool gcn_sdma_crtc_mostra(const gcn_crtc_t *c, uint64_t mc_tela, uint32_t pitch_px);

/* La cabecera del microcódigo (amdgpu_ucode.h: common_firmware_header + sdma_firmware_header_v1_0). */
typedef struct {
    uint32_t tam_total, tam_cabeca;
    uint16_t cab_maior, cab_menor, ip_maior, ip_menor;
    uint32_t versao;                 /* ucode_version: lo que se escribe en SDMA0_UCODE_ADDR al terminar */
    uint32_t ucode_bytes, ucode_desloc;
    uint32_t crc_cabeca;             /* el crc32 de la cabecera (amdgpu no lo comprueba; solo para el log) */
    uint32_t versao_funcoes;         /* ucode_feature_version (>= 20: burst_nop) */
    uint32_t jt_desloc, jt_tam;
    uint32_t crc32;                  /* el CRC-32 (IEEE, el de zlib) del archivo entero */
} gcn_fw_t;
#define GCN_FW_MAX_UCODE  (64u * 1024u)   /* ninguno de linux-firmware pasa de 11 KB */

/* Analiza el archivo: false y el motivo si no vale (tamaños que no cuadran, cabecera que no es la 1.x, IP que no
 * es «ip_sdma», microcódigo que no es de palabras enteras o fuera del archivo). */
bool gcn_fw_analisar(const uint8_t *b, uint32_t n, int ip_sdma, gcn_fw_t *f, char *motivo, int nm);
/* r3c (D618): el microcódigo del CP (PFP, ME, CE: gfx_firmware_header_v1_0, IP «ip_gfx», 8 en VI) o del RLC
 * (rlc = true: rlc_firmware_header_v2_0, la cabecera 2.x). Lo común es igual que en el SDMA; cambia dónde va la tabla
 * de saltos (jt_desloc, jt_tam: 36/40 en el CP, 0 en el RLC; la carga directa no la usa). */
bool gcn_fw_analisar_gfx(const uint8_t *b, uint32_t n, int ip_gfx, bool rlc, gcn_fw_t *f, char *motivo, int nm);
/* ¿Es uno de los archivos de linux-firmware (etiqueta 20241110) que lleva SaguiOS, con su tamaño y su CRC-32?
 * «nome» es la ruta dentro de /lib/firmware ("amdgpu/carrizo_sdma.bin"). */
bool gcn_fw_conhecido(const char *nome, uint32_t tam, uint32_t crc32);
uint32_t gcn_crc32(const uint8_t *b, uint32_t n);

/* Paquetes del SDMA (v2 y v3 son iguales en lo que usa el 2D). Direcciones de 64 bits del MC (VMID 0). */
#define SDMA_OP_NOP          0u
#define SDMA_OP_COPY         1u
#define SDMA_OP_WRITE        2u
#define SDMA_OP_FENCE        5u
#define SDMA_OP_CONST_FILL   11u
#define SDMA_SUBOP_LINEAR    0u
#define SDMA_CABECA(op, sub, extra) ((((uint32_t)(extra) & 0xFFFFu) << 16) | (((uint32_t)(sub) & 0xFFu) << 8) | ((uint32_t)(op) & 0xFFu))
#define SDMA_FILL_DW         0x8000u   /* extra de CONSTANT_FILL: FILLSIZE = 2 (palabras de 32 bits) */
#define SDMA_NOP             SDMA_CABECA(SDMA_OP_NOP, 0, 0)
#define SDMA_MAX_BYTES       0x1FFFE0u /* por paquete (lo menor de CIK y VI, múltiplo de 32) */
#define SDMA_PKT_COPIAR_DW   7
#define SDMA_PKT_ENCHER_DW   5
#define SDMA_PKT_ESCREVER_DW 5
#define SDMA_PKT_VALLA_DW    4
#define SDMA_ALINHA_DW       16        /* align_mask 0xf del anillo */
int sdma_pkt_copiar(uint32_t *p, uint64_t dst, uint64_t src, uint32_t bytes);   /* 7, o 0 si no vale */
int sdma_pkt_encher(uint32_t *p, uint64_t dst, uint32_t valor, uint32_t bytes); /* 5, o 0 si no vale (múltiplo de 4) */
int sdma_pkt_escrever(uint32_t *p, uint64_t dst, uint32_t valor);               /* 5 */
int sdma_pkt_valla(uint32_t *p, uint64_t dst, uint32_t valor);                  /* 4 */

/* D608 (revisión de velocidad, 2026-12-03): COPY_LINEAR_SUB_WINDOW (op 1, sub 4), un rectángulo entero en un paquete
 * de 13 palabras en vez de una copia lineal por fila. Es lo que emite radeonsi en GFX7/8 para copiar entre texturas
 * lineales (Mesa 25.2, si_sdma_copy_image.c, rama «Linear -> linear sub-window copy»): cabecera con log2 de los bytes
 * por elemento en 31:29; origen bajo/alto; x | y << 16; z | (pitch - 1) << 16; pitch de capa - 1; lo mismo del
 * destino; y el tamaño: en CIK (GFX7) ancho | alto << 16 y profundidad, en VI (GFX8) ancho - 1 | (alto - 1) << 16 y
 * profundidad - 1. x, y, ancho, alto y pitch caben en 14 bits (SDMA v2.4/v3); en Bonaire y Kaveri el rectángulo no
 * puede llegar a 16384 (aquí nunca: se exige x + ancho < 16384 y lo mismo en y). Las direcciones, de palabras. El
 * driver no lo usa hasta que lo prueba en su página de control (prueba 5) con márgenes alrededor. */
#define SDMA_SUBOP_JANELA    4u
#define SDMA_PKT_JANELA_DW   13
#define SDMA_JANELA_MAX      16384
int sdma_pkt_copiar_janela(uint32_t *p, bool cik, uint64_t dst, int dx, int dy, uint32_t dpitch_px, uint64_t src, int ox,
                           int oy, uint32_t opitch_px, int l, int a);   /* 13, o 0 si no cabe en los campos */

/* Rectángulos de la pantalla con COPY_LINEAR_SUB_WINDOW (32 bits por píxel): uno solo si origen y destino no se tocan;
 * si se tocan con filas distintas, franjas de |dy - oy| filas (cada una sin solape) en el orden que no pisa lo que
 * falta por leer, como la D246; en la misma fila, por la zona de paso (dos paquetes y una barrera por franja). */
typedef struct {
    void *ctx;
    /* dst/src: la dirección del MC (32 bits bajos) del píxel (0,0) de la superficie; x, y dentro de ella. */
    bool (*janela)(void *ctx, uint32_t dst, int dx, int dy, uint32_t src, int ox, int oy, int l, int a);
    bool (*barreira)(void *ctx);
} gcn_saida_janela_t;
bool gcn_copiar_ret_janela(const r600_geo_t *g, const gcn_saida_janela_t *s, int ox, int oy, int dx, int dy, int l, int a);

/* D618 (GART): un rectángulo de 32 bits entre dos superficies lineales cualesquiera (direcciones de 64 bits del MC o de
 * la GART, pasos en bytes múltiplos de 4), sin solape entre ellas. Con «janela», una COPY_LINEAR_SUB_WINDOW con las
 * bases bajadas a 256 bytes (lo que sobra pasa a x: la prueba 5 del driver usa bases así); si los campos no lo
 * admiten (x + ancho más allá del paso), o sin «janela», una COPY lineal por fila. «emitir» recibe cada paquete. */
typedef bool (*gcn_emitir_t)(void *ctx, const uint32_t *p, int n);
bool gcn_copiar_superficie(bool janela, bool cik, gcn_emitir_t emitir, void *ctx, uint64_t dst, uint32_t dp, int dx, int dy,
                           uint64_t src, uint32_t sp, int ox, int oy, int l, int a);

#endif
