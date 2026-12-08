// SPDX-License-Identifier: GPL-2.0-or-later
/* crc32c.c - CRC32c (polinomio 0x1EDC6F41, en orden reflejado 0x82F63B78) y CRC16
 * (polinomio 0x8005, reflejado 0xA001). Tablas de 256 entradas calculadas la primera vez.
 * Ver crc32c.h y D326. D623: el CRC32c va de 8 en 8 bytes («slice-by-8»: 8 tablas derivadas
 * de la primera), unas 5 veces más rápido; XFS suma cada metadato que escribe. */
#include "crc32c.h"

static uint32_t tabela32[8][256];
static uint16_t tabela16[256];
static bool pronta;

static void preparar(void)
{
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        uint16_t d = (uint16_t)i;
        for (int k = 0; k < 8; k++) {
            c = (c & 1) ? (c >> 1) ^ 0x82F63B78u : c >> 1;
            d = (uint16_t)((d & 1) ? (d >> 1) ^ 0xA001u : d >> 1);
        }
        tabela32[0][i] = c;
        tabela16[i] = d;
    }
    for (int k = 1; k < 8; k++)
        for (uint32_t i = 0; i < 256; i++)
            tabela32[k][i] = (tabela32[k - 1][i] >> 8) ^ tabela32[0][tabela32[k - 1][i] & 0xFF];
    pronta = true;
}

uint32_t crc32c(uint32_t crc, const void *p, uint32_t n)
{
    if (!pronta) preparar();
    const uint8_t *b = p;
    const uint32_t (*t)[256] = tabela32;
    for (; n >= 8; n -= 8, b += 8) {
        uint32_t a = crc ^ ((uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24);
        crc = t[7][a & 0xFF] ^ t[6][(a >> 8) & 0xFF] ^ t[5][(a >> 16) & 0xFF] ^ t[4][a >> 24] ^
              t[3][b[4]] ^ t[2][b[5]] ^ t[1][b[6]] ^ t[0][b[7]];
    }
    while (n--) crc = t[0][(crc ^ *b++) & 0xFF] ^ (crc >> 8);
    return crc;
}

uint16_t crc16_ext4(uint16_t crc, const void *p, uint32_t n)
{
    if (!pronta) preparar();
    const uint8_t *b = p;
    while (n--) crc = (uint16_t)(tabela16[(crc ^ *b++) & 0xFF] ^ (crc >> 8));
    return crc;
}
