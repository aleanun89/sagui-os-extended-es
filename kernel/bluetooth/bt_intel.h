// SPDX-License-Identifier: GPL-2.0-or-later
/* bt_intel.h - firmware de los Bluetooth Intel de las tarjetas Wi-Fi AX201 (8087:0026) y AX210 (8087:0032), D516.
 *
 * EXPERIMENTAL, sin probar en hardware. Arrancan en un «cargador de arranque» (bootloader) que no es un
 * controlador HCI completo: hay que mandarle por órdenes de fabricante el firmware firmado (ibt-*.sfi), reiniciarlo
 * en «modo operativo» y después mandarle la configuración (ibt-*.ddc). Dos generaciones:
 *   - versión clásica (Read_Version 0xFC05 sin parámetros, hw_variant 0x11-0x14: AX201 = 0x13 «19»):
 *     fichero intel/ibt-<variante>-<revisión hw>-<revisión fw>.sfi; cabecera RSA de 644 bytes.
 *   - versión TLV (0xFC05 con 0xFF, hw_variant >= 0x17: AX210): intel/ibt-<cnvi_top>-<cnvr_top>.sfi;
 *     cabeceras RSA (644) y ECDSA (320), se usa la del «sbe_type».
 * Secuencia (como iwmbtfw de FreeBSD, BSD-2-Clause, y btintel de Linux como contraste; código propio):
 *   0xFC05 (versión) -> [clásica: 0xFC0D parámetros de arranque] -> cabecera CSS por «secure send» (0xFC09 por el
 *   bulk de salida, fragmentos de tipo 0 CSS, 3 clave pública, 2 firma) -> el búfer de órdenes en trozos de 252
 *   (tipo 1) -> evento de fabricante 0x06 (descarga completa) -> 0xFC01 (reinicio con el boot_param de la orden
 *   0xFC0E del propio fichero) -> evento 0x02 (arrancó) -> 0xFC05 otra vez -> DDC (0xFC8B) -> máscara (0xFC52).
 * La parte pura (versión, nombres, cabeceras, troceado, DDC) se prueba en el PC (tests/bt_intel_unidad.c). */
#ifndef SAGUI_BT_INTEL_H
#define SAGUI_BT_INTEL_H
#include "bt.h"

#define BT_INTEL_VID 0x8087

/* ¿Es un Bluetooth Intel de los que se cargan así? (por VID:PID, antes de hablar con él) */
bool bt_intel_eh(uint16_t vid, uint16_t pid);

typedef struct {
    bool     tlv;                 /* respuesta TLV (AX210 y siguientes) o la clásica */
    uint8_t  hw_platform, hw_variant, hw_revision, fw_variant, fw_revision;
    uint8_t  fw_build_num, fw_build_ww, fw_build_yy, fw_patch_num;
    uint32_t cnvi_top, cnvr_top, cnvi_bt, cnvr_bt;
    uint16_t dev_rev_id;
    uint8_t  img_type, limited_cce, sbe_type;
    bool     operativo, cargador;  /* ya corre el firmware; está en el cargador de arranque */
} bt_intel_ver_t;

#define BT_INTEL_FW_CARGADOR   0x06   /* fw_variant (clásica) */
#define BT_INTEL_FW_OPERATIVO  0x23
#define BT_INTEL_IMG_CARGADOR  0x01   /* img_type (TLV) */
#define BT_INTEL_IMG_OPERATIVO 0x03

/* «r» son los parámetros de retorno de 0xFC05 (con el byte de estado delante). 0 = entendida; <0 = no. */
int bt_intel_versao(const uint8_t *r, int n, bt_intel_ver_t *v);

/* 0xFC0D (solo la clásica): parámetros de arranque. */
typedef struct { uint16_t dev_revid; uint8_t limited_cce, secure_boot; } bt_intel_boot_t;
int bt_intel_boot(const uint8_t *r, int n, bt_intel_boot_t *b);

/* Nombre del fichero en /lib/firmware: «intel/ibt-19-0-4.sfi» o «intel/ibt-0041-0041.sfi» (ext = "sfi" o "ddc").
 * alternativo = 1: el nombre al que apuntan todos los enlaces de su familia en linux-firmware (ibt-19-* -> ibt-19-0-4),
 * para cuando la combinación exacta no está. 0 = bien; <0 = la variante no se sabe cargar. */
int bt_intel_nome(const bt_intel_ver_t *v, const bt_intel_boot_t *b, const char *ext, int alternativo, char *out, int max);

/* Comprueba la cabecera del .sfi y dice dónde empieza el búfer de órdenes (<0 = no vale). */
#define BT_INTEL_RSA_TAM   644
#define BT_INTEL_ECDSA_TAM 320
int bt_intel_sfi(const uint8_t *fw, int n, uint8_t hw_variant, uint8_t sbe_type);

/* Troceado del .sfi en fragmentos de «secure send»: primero la cabecera CSS y después el búfer de órdenes en trozos
 * de órdenes HCI enteras (hasta 252 bytes, múltiplos de 4 salvo los de 252). Ir llamando hasta que devuelva 0. */
typedef struct {
    const uint8_t *fw;
    int n, ini, pos, pronto, fase, k;
    uint8_t sbe;
    uint32_t boot_param;         /* el de la orden 0xFC0E del búfer (para el reinicio) */
    bool tem_boot_param;
} bt_intel_frag_t;
void bt_intel_frag_iniciar(bt_intel_frag_t *f, const uint8_t *fw, int n, int ini, uint8_t sbe_type);
/* 1 = un fragmento (tipo, puntero y longitud), 0 = no quedan, <0 = el búfer está mal. */
int  bt_intel_frag_seguinte(bt_intel_frag_t *f, uint8_t *tipo, const uint8_t **p, int *len);

/* DDC: registros «longitud, identificador(2), datos»; cada uno se manda entero (longitud + 1 bytes) con 0xFC8B. */
int bt_intel_ddc_seguinte(const uint8_t *d, int n, int *pos, const uint8_t **p, int *len);   /* 1, 0 = fin, <0 = corrupto */

/* Carga completa por la plataforma (bloquea la tarea «bluetooth» unos segundos). 0 = no hacía falta (ya operativo o
 * no es Intel), 1 = firmware cargado y operativo, <0 = fallo (el texto en bt_intel_estado()). */
int bt_intel_cargar(const bt_plat_t *p);
const char *bt_intel_estado(void);

#endif
