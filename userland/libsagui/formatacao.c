// SPDX-License-Identifier: GPL-2.0-or-later
/* formatacao.c - formatear FAT32, ext2, ext3 y ext4, y hacer crecer un FAT32 (D179, D622).
 *
 * FAT32 según la especificación de Microsoft (fatgen103): 32 sectores reservados,
 * dos FAT, raíz en el clúster 2, FSInfo en el sector 1 y copia del arranque en el 6;
 * el tamaño del clúster sale de la tabla de la especificación y el de la FAT de
 * su fórmula. ext2 "revisión 1" como el mke2fs de Linux con lo mínimo: inodos de
 * 128 bytes, superbloque disperso (sparse_super), tipo en las entradas de carpeta
 * (filetype) y archivos grandes (large_file); las tres las escribe el ext2.c del
 * kernel. La raíz y lost+found (e2fsck la pide).
 *
 * Orden de escritura: primero se ponen a cero los metadatos y lo que diga cómo era
 * el volumen anterior (sectores 0-3: un FAT32 viejo tapaba el ext2 nuevo), y el
 * superbloque o el sector de arranque van al final: un formateo cortado a medias no
 * parece un volumen válido. */
#include "particoes.h"

static void po16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void po32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void erro_txt(char *erro, int max, const char *fmt, ...)
{
    if (!erro || max <= 0) return;
    va_list ap;
    va_start(ap, fmt);
    formatar_lista(erro, (size_t)max, fmt, ap);
    va_end(ap);
}

static void avisar(fs_progresso_t p, void *ctx, int pc) { if (p) p(pc, ctx); }

static uint32_t aleatorio32(void)
{
    uint32_t v = 0;
    if (bytes_aleatorios(&v, 4) != 4) v = tempo_ms() * 2654435761u;
    return v;
}

/* Poner a cero los metadatos de un sistema de archivos (tablas de inodos de ext2, FAT, mapa de exFAT).
 *
 * D338 (v8.4.4) leía antes cada trozo de 128 KB y solo escribía los que no eran todo ceros. D388 (2026-11-19) lo
 * quita: SIEMPRE se escribe. Un /home ampliado en un portátil real (el Amilo, 884 grupos) quedó con cientos de
 * inodos basura (restos de un ext4 viejo) en las tablas de los grupos nuevos y el kernel lo dejó de solo lectura.
 * En QEMU (IDE y AHCI, con el disco sin TRIM para que lea) sale limpio (h388 F y G): fiarse de una lectura que dice
 * «ceros» para NO escribir metadatos es lo único que puede dejar basura, y basta con que esa lectura no sea fiel una
 * vez (un SSD que devuelve ceros de lo descartado y luego otra cosa, la caché, un controlador): el precio es un
 * sistema de archivos que no se monta con escritura. La ganancia era pequeña (la tabla de D338: 22,2 s con el
 * espacio limpio y 22,0 s con el sucio, en el que todo se escribe). "z" lleva la cuenta (sectores escritos). */
int fs_zerar(const char *vol, uint32_t lba, uint32_t n, fs_zerar_t *z)
{
    z->decidido = true;
    z->so_escrever = true;
    int r = blocos_zerar(vol, lba, n);   /* de DBLOCO_MAX_SETORES (128 KB) en DBLOCO_MAX_SETORES */
    if (r < 0) return r;
    z->escritos += n;
    return 0;
}

/* D388 (2026-11-19): el TRIM al formatear, SOLO de los datos libres [de, ate) (sectores del volumen), nunca de lo que
 * el formateo escribe después (superbloques, tablas de grupos, mapas, tablas de inodos, FAT, raíz). Antes se descartaba
 * el volumen entero y luego se escribían los metadatos encima: el /home del Amilo (SSD TOSHIBA A100, AHCI con TRIM),
 * formateado así, tenía al rato en las tablas de inodos restos del ext4 de antes, como si el SSD hubiera aplicado el
 * descarte después de las escrituras (hay SSD que descartan en segundo plano). Sin solaparse, eso no puede pasar. */
static void fs_descartar_dados(const char *vol, uint32_t de, uint32_t ate)
{
    if (ate > de) blocos_descartar(vol, de, ate - de);
}

/* Pone a cero n sectores avisando del progreso entre pc0 y pc1. */
static int zerar_com_progresso(const char *vol, uint32_t lba, uint32_t n, fs_progresso_t p, void *ctx, int pc0, int pc1, fs_zerar_t *z)
{
    uint32_t feito = 0, passo = 2048;
    fs_zerar_t local;
    if (!z) { memset(&local, 0, sizeof local); z = &local; }
    while (feito < n) {
        uint32_t q = n - feito > passo ? passo : n - feito;
        int r = fs_zerar(vol, lba + feito, q, z);
        if (r < 0) return r;
        feito += q;
        avisar(p, ctx, pc0 + (int)((uint32_t)(pc1 - pc0) * (feito >> 8) / ((n >> 8) + 1)));
    }
    return 0;
}

/* ------------------------------------------------------------ FAT32 */

static void rotulo_fat(const char *r, char *s)
{
    memset(s, ' ', 11);
    for (int i = 0; r && r[i] && i < 11; i++) {
        char c = r[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) c = '_';
        s[i] = c;
    }
}

int fs_formatar_fat32(const char *vol, const char *rotulo, fs_progresso_t prog, void *ctx, char *erro, int max)
{
    info_bloco_t inf;
    int r = blocos_info(vol, &inf);
    if (r < 0) { erro_txt(erro, max, "%s: %s", vol, nome_erro(r)); return r; }
    uint32_t tot = inf.setores;
    if (tot < 67584) { erro_txt(erro, max, "FAT32 necesita al menos 33 MB (%s tiene %u MB)", vol, tot / 2048); return ERRO_INVALIDO; }
    uint32_t spc = tot <= 532480 ? 1 : tot <= 16777216 ? 8 : tot <= 33554432 ? 16 : tot <= 67108864 ? 32 : 64;
    const uint32_t rsvd = 32, nfats = 2;
    uint32_t fatsz = 0, clusters = 0;
    for (;;) {
        uint32_t t1 = tot - rsvd, t2 = (256 * spc + nfats) / 2;
        fatsz = (t1 + t2 - 1) / t2;
        clusters = (tot - rsvd - nfats * fatsz) / spc;
        if (clusters >= 65525 || spc == 1) break;
        spc /= 2;
    }
    if (clusters < 65525) { erro_txt(erro, max, "%s es demasiado pequeña para FAT32", vol); return ERRO_INVALIDO; }
    /* D213: la FAT, con sitio para que el volumen crezca sin mover nada (el doble; desde
     * 256 MB, el cuádruple), si con eso siguen saliendo clústeres de FAT32. */
    {
        uint64_t margem = tot >= 524288 ? 4 : 2;
        uint32_t fat_m = (uint32_t)(((uint64_t)tot * margem / spc + 2) * 4 / 512 + 1);
        if (fat_m > fatsz && tot > rsvd + nfats * fat_m) {
            uint32_t cl = (tot - rsvd - nfats * fat_m) / spc;
            if (cl >= 65525) { fatsz = fat_m; clusters = cl; }
        }
    }
    if (clusters > fatsz * 128 - 2) clusters = fatsz * 128 - 2;

    avisar(prog, ctx, 0);
    /* SSD: lo de antes, fuera (TRIM), pero solo los clústeres de datos que quedan libres, nunca lo que se escribe aquí
     * (reservados, FAT, raíz): ver fs_descartar_dados. */
    if (inf.trim == TRIM_SIM && tot > rsvd + nfats * fatsz + spc) fs_descartar_dados(vol, rsvd + nfats * fatsz + spc, tot);
    /* Los reservados (y con ellos cualquier superbloque ext viejo en el sector 2). */
    r = blocos_zerar(vol, 0, rsvd);
    if (r < 0) goto falha;
    for (uint32_t f = 0; f < nfats; f++) {
        r = zerar_com_progresso(vol, rsvd + f * fatsz, fatsz, prog, ctx, 2 + (int)f * 45, 47 + (int)f * 45, NULL);
        if (r < 0) goto falha;
    }
    uint32_t dados = rsvd + nfats * fatsz;
    r = blocos_zerar(vol, dados, spc);   /* la raíz */
    if (r < 0) goto falha;

    uint8_t s[512];
    char lab[11];
    rotulo_fat(rotulo, lab);
    /* Primer sector de cada FAT: medio, fin de cadena y la raíz (clúster 2) ocupada. */
    memset(s, 0, 512);
    po32(s, 0x0FFFFFF8); po32(s + 4, 0x0FFFFFFF); po32(s + 8, 0x0FFFFFFF);
    for (uint32_t f = 0; f < nfats; f++) if ((r = blocos_escrever(vol, rsvd + f * fatsz, 1, s)) < 0) goto falha;
    /* La etiqueta como entrada de la raíz (Windows la lee de aquí); sin etiqueta, "NO NAME". */
    if (rotulo && rotulo[0]) {
        memset(s, 0, 512);
        memcpy(s, lab, 11);
        s[11] = 0x08;
        if ((r = blocos_escrever(vol, dados, 1, s)) < 0) goto falha;
    } else memcpy(lab, "NO NAME    ", 11);
    /* FSInfo (1 y su copia en 7). */
    memset(s, 0, 512);
    po32(s, 0x41615252); po32(s + 484, 0x61417272);
    po32(s + 488, clusters - 1); po32(s + 492, 3);
    po32(s + 508, 0xAA550000);
    if ((r = blocos_escrever(vol, 1, 1, s)) < 0 || (r = blocos_escrever(vol, 7, 1, s)) < 0) goto falha;
    /* El sector de arranque (6 = copia; el 0, el último de todo). */
    memset(s, 0, 512);
    s[0] = 0xEB; s[1] = 0x58; s[2] = 0x90;
    memcpy(s + 3, "SAGUIOS ", 8);
    po16(s + 11, 512); s[13] = (uint8_t)spc; po16(s + 14, rsvd); s[16] = (uint8_t)nfats;
    s[21] = 0xF8; po16(s + 24, 63); po16(s + 26, 255);
    po32(s + 28, inf.inicio); po32(s + 32, tot);
    po32(s + 36, fatsz); po32(s + 44, 2); po16(s + 48, 1); po16(s + 50, 6);
    s[64] = 0x80; s[66] = 0x29; po32(s + 67, aleatorio32());
    memcpy(s + 71, lab, 11);
    memcpy(s + 82, "FAT32   ", 8);
    /* Código: "int 18h" (la BIOS prueba el siguiente disco) y parar. */
    s[90] = 0xCD; s[91] = 0x18; s[92] = 0xF4; s[93] = 0xEB; s[94] = 0xFD;
    s[510] = 0x55; s[511] = 0xAA;
    if ((r = blocos_escrever(vol, 6, 1, s)) < 0 || (r = blocos_escrever(vol, 0, 1, s)) < 0) goto falha;
    avisar(prog, ctx, 100);
    registrar("formatar: %s FAT32 \"%s\", %u sectores, %u por cluster, FAT de %u, %u clusters", vol, rotulo ? rotulo : "",
              tot, spc, fatsz, clusters);
    return 0;
falha:
    erro_txt(erro, max, "error al escribir en %s: %s (el volumen queda sin formato válido)", vol, nome_erro(r));
    return r;
}

/* ------------------------------------------------------------ exFAT (D325) */

static void po64(uint8_t *p, uint64_t v) { po32(p, (uint32_t)v); po32(p + 4, (uint32_t)(v >> 32)); }

/* Rotación a la derecha de las sumas de verificación de exFAT. */
static uint32_t soma32_exfat(uint32_t s, const uint8_t *b, uint32_t n, bool pula_flags)
{
    for (uint32_t i = 0; i < n; i++) {
        if (pula_flags && (i == 106 || i == 107 || i == 112)) continue;
        s = ((s & 1) ? 0x80000000u : 0) + (s >> 1) + b[i];
    }
    return s;
}

/* Formatea exFAT como manda la especificación pública de Microsoft (2019): región de arranque
 * (sectores 0-11) y su copia (12-23), una FAT, y en el montón el mapa de bits, la tabla de
 * mayúsculas (la mínima: ASCII y Latin-1, comprimida) y la raíz con la etiqueta. Clústeres de
 * 4 KB (hasta 256 MB), 32 KB (hasta 32 GB) y 128 KB (más), como el formateo de Windows. */
int fs_formatar_exfat(const char *vol, const char *rotulo, fs_progresso_t prog, void *ctx, char *erro, int max)
{
    info_bloco_t inf;
    int r = blocos_info(vol, &inf);
    if (r < 0) { erro_txt(erro, max, "%s: %s", vol, nome_erro(r)); return r; }
    uint32_t tot = inf.setores;
    if (tot < 4096) { erro_txt(erro, max, "exFAT necesita al menos 2 MB (%s tiene %u KB)", vol, tot / 2); return ERRO_INVALIDO; }
    uint32_t spc = tot <= 524288 ? 8 : tot <= 67108864 ? 64 : 256;
    while (spc > 1 && tot / spc < 64) spc /= 2;
    uint32_t spc_sh = 0;
    while ((1u << spc_sh) < spc) spc_sh++;
    uint32_t bpc = spc * 512, fat_off = 32, fat_len = 0, heap_off = 0, count = 0;
    for (int k = 0; k < 4; k++) {   /* la FAT depende de los clústeres y los clústeres de la FAT */
        fat_len = (count + 2) * 4 / 512 + 1;
        heap_off = (fat_off + fat_len + spc - 1) / spc * spc;
        if (heap_off >= tot) { erro_txt(erro, max, "%s es demasiado pequeña para exFAT", vol); return ERRO_INVALIDO; }
        count = (tot - heap_off) / spc;
    }
    /* Tabla de mayúsculas mínima y comprimida (0xFFFF, n = n caracteres sin cambio). */
    uint16_t up[160];
    uint32_t nup = 0;
    up[nup++] = 0xFFFF; up[nup++] = 0x61;                                   /* 0x00-0x60 */
    for (uint32_t c = 'A'; c <= 'Z'; c++) up[nup++] = (uint16_t)c;          /* a-z */
    up[nup++] = 0xFFFF; up[nup++] = 0xE0 - 0x7B;                            /* 0x7B-0xDF */
    for (uint32_t c = 0xC0; c <= 0xDE; c++) up[nup++] = (uint16_t)(c == 0xD7 ? 0xF7 : c);   /* 0xE0-0xFE */
    up[nup++] = 0x178;                                                      /* 0xFF */
    uint32_t up_bytes = nup * 2, bm_bytes = (count + 7) / 8;
    uint32_t bm_cl = (bm_bytes + bpc - 1) / bpc, up_cl = (up_bytes + bpc - 1) / bpc;
    uint32_t c_bm = 2, c_up = c_bm + bm_cl, c_raiz = c_up + up_cl, usados = bm_cl + up_cl + 1;
    if (c_raiz - 1 > count) { erro_txt(erro, max, "%s es demasiado pequeña para exFAT", vol); return ERRO_INVALIDO; }

    avisar(prog, ctx, 0);
    {   /* SSD: solo los clústeres libres (tras la raíz), nunca lo que se escribe aquí (fs_descartar_dados) */
        uint32_t livre = heap_off + (c_raiz - 1) * spc;
        if (inf.trim == TRIM_SIM && livre < tot) fs_descartar_dados(vol, livre, tot);
    }
    /* Lo que diga cómo era el volumen anterior fuera (región de arranque, FAT, mapa y raíz). */
    if ((r = blocos_zerar(vol, 0, 32)) < 0) goto falha;
    if ((r = zerar_com_progresso(vol, fat_off, fat_len, prog, ctx, 2, 40, NULL)) < 0) goto falha;
    if ((r = zerar_com_progresso(vol, heap_off, bm_cl * spc, prog, ctx, 40, 70, NULL)) < 0) goto falha;
    if ((r = blocos_zerar(vol, heap_off + (c_raiz - 2) * spc, spc)) < 0) goto falha;

    uint8_t *buf = aloca(bpc > 32768 ? 32768 : (bpc < 4096 ? 4096 : bpc));
    uint8_t *bm = aloca(((usados + 7) / 8 + 511) / 512 * 512);
    if (!buf || !bm) { if (buf) libera(buf); if (bm) libera(bm); return ERRO_SEM_MEMORIA; }
    /* FAT: medio, fin, y las cadenas del mapa, la tabla y la raíz (cada una seguida). */
    memset(buf, 0, 512);
    po32(buf, 0xFFFFFFF8); po32(buf + 4, 0xFFFFFFFF);
    uint32_t ult = c_raiz;
    if (ult + 1 > 126) { erro_txt(erro, max, "formato exFAT: el mapa de bits no cabe en el primer sector de la FAT"); libera(buf); libera(bm); return ERRO_INVALIDO; }
    for (uint32_t c = c_bm; c <= ult; c++) {
        bool fin = c == c_up - 1 || c == c_raiz - 1 || c == c_raiz;
        po32(buf + c * 4, fin ? 0xFFFFFFFFu : c + 1);
    }
    if ((r = blocos_escrever(vol, fat_off, 1, buf)) < 0) goto falha2;
    /* Mapa de bits con lo usado. */
    memset(bm, 0, ((usados + 7) / 8 + 511) / 512 * 512);
    for (uint32_t i = 0; i < usados; i++) bm[i >> 3] |= (uint8_t)(1u << (i & 7));
    if ((r = blocos_escrever(vol, heap_off, ((usados + 7) / 8 + 511) / 512, bm)) < 0) goto falha2;
    /* Tabla de mayúsculas. */
    uint32_t suma_up = 0;
    {
        uint8_t *t = aloca(up_cl * bpc);
        if (!t) { libera(buf); libera(bm); return ERRO_SEM_MEMORIA; }
        memset(t, 0, up_cl * bpc);
        for (uint32_t i = 0; i < nup; i++) po16(t + i * 2, up[i]);
        suma_up = soma32_exfat(0, t, up_bytes, false);
        r = blocos_escrever(vol, heap_off + (c_up - 2) * spc, up_cl * spc, t);
        libera(t);
        if (r < 0) goto falha2;
    }
    /* Raíz: etiqueta (0x83), mapa de bits (0x81) y tabla de mayúsculas (0x82). */
    memset(buf, 0, 512);
    uint32_t ne = 0;
    if (rotulo && rotulo[0]) {
        uint8_t *e = buf;
        int n = 0;
        for (; rotulo[n] && n < 11; n++) po16(e + 2 + n * 2, (uint8_t)rotulo[n]);
        e[0] = 0x83; e[1] = (uint8_t)n;
        ne = 1;
    }
    uint8_t *e = buf + ne * 32;
    e[0] = 0x81; po32(e + 20, c_bm); po64(e + 24, bm_bytes);
    e = buf + (ne + 1) * 32;
    e[0] = 0x82; po32(e + 4, suma_up); po32(e + 20, c_up); po64(e + 24, up_bytes);
    if ((r = blocos_escrever(vol, heap_off + (c_raiz - 2) * spc, 1, buf)) < 0) goto falha2;
    /* Región de arranque: sector 0, sectores extendidos 1-8 (firma 0xAA550000 al final), 9-10
     * vacíos y el 11 con la suma; después, la copia en 12-23. */
    uint32_t serie = aleatorio32();
    uint8_t *rg = aloca(12 * 512);
    if (!rg) { libera(buf); libera(bm); return ERRO_SEM_MEMORIA; }
    memset(rg, 0, 12 * 512);
    uint8_t *b0 = rg;
    b0[0] = 0xEB; b0[1] = 0x76; b0[2] = 0x90;
    memcpy(b0 + 3, "EXFAT   ", 8);
    po64(b0 + 64, inf.inicio);
    po64(b0 + 72, tot);
    po32(b0 + 80, fat_off); po32(b0 + 84, fat_len); po32(b0 + 88, heap_off); po32(b0 + 92, count);
    po32(b0 + 96, c_raiz); po32(b0 + 100, serie);
    b0[104] = 0; b0[105] = 1;            /* revisión 1.00 */
    b0[108] = 9; b0[109] = (uint8_t)spc_sh; b0[110] = 1; b0[111] = 0x80;
    b0[112] = (uint8_t)(usados * 100 / count);
    memset(b0 + 120, 0xF4, 390);         /* código de arranque: parar */
    b0[510] = 0x55; b0[511] = 0xAA;
    for (int k = 1; k <= 8; k++) po32(rg + k * 512 + 508, 0xAA550000);
    uint32_t sm = soma32_exfat(0, rg, 11 * 512, true);
    for (int i = 0; i < 128; i++) po32(rg + 11 * 512 + i * 4, sm);
    r = blocos_escrever(vol, 12, 12, rg);   /* la copia primero; el sector 0 es lo último de todo */
    if (r >= 0) r = blocos_escrever(vol, 1, 11, rg + 512);
    if (r >= 0) r = blocos_escrever(vol, 0, 1, rg);
    libera(rg); libera(buf); libera(bm);
    if (r < 0) goto falha;
    avisar(prog, ctx, 100);
    registrar("formatar: %s exFAT \"%s\", %u sectores, %u por cluster, %u clusters", vol, rotulo ? rotulo : "", tot, spc, count);
    return 0;
falha2:
    libera(buf); libera(bm);
falha:
    erro_txt(erro, max, "error al escribir en %s: %s (el volumen queda sin formato válido)", vol, nome_erro(r));
    return r;
}

/* Hacer crecer un FAT32 hasta el tamaño de su partición, si su FAT da para ello (D213: las
 * de las imágenes y las que formatea SaguiOS traen la FAT con sitio de sobra). No se amplía la
 * FAT moviéndola hacia los sectores reservados: con 32 reservados darían como mucho 12 sectores
 * más por FAT (1.536 clústeres), y un corte a medias dejaría las dos FAT estropeadas. */
int fs_crescer_fat32(const char *vol, char *msg, int max)
{
    info_bloco_t inf;
    uint8_t s[512];
    int r = blocos_info(vol, &inf);
    if (r < 0 || (r = blocos_ler(vol, 0, 1, s)) < 0) { erro_txt(msg, max, "%s: %s", vol, nome_erro(r)); return r; }
    if (s[510] != 0x55 || s[511] != 0xAA || memcmp(s + 82, "FAT32   ", 8) != 0) { erro_txt(msg, max, "%s no es FAT32", vol); return ERRO_FORMATO; }
    uint32_t spc = s[13], rsvd = le16(s + 14), nf = s[16], tot = le32(s + 32), fatsz = le32(s + 36);
    if (!spc || !nf || !fatsz) { erro_txt(msg, max, "%s: FAT32 con datos incoherentes", vol); return ERRO_FORMATO; }
    uint32_t dados = rsvd + nf * fatsz;
    if (inf.setores <= tot) { erro_txt(msg, max, "el sistema de archivos ya ocupa toda la partición"); return 0; }
    uint32_t velhos = (tot - dados) / spc, novos = (inf.setores - dados) / spc, maximo = fatsz * 128 - 2;
    if (novos > maximo) novos = maximo;
    if (novos <= velhos) {
        erro_txt(msg, max, "la FAT de %s no tiene sitio para más clústeres: el sistema de archivos se queda en %u MB", vol, tot / 2048);
        return 0;
    }
    /* Las entradas nuevas de la FAT tienen que estar libres (a cero). */
    uint8_t *f = aloca(64 * 512);
    if (!f) return ERRO_SEM_MEMORIA;
    uint32_t prim = (velhos + 2) * 4 / 512, ult = (novos + 2 - 1) * 4 / 512;
    for (uint32_t sec = prim; sec <= ult; sec += 64) {
        uint32_t q = ult - sec + 1 > 64 ? 64 : ult - sec + 1;
        if ((r = blocos_ler(vol, rsvd + sec, q, f)) < 0) { libera(f); return r; }
        for (uint32_t i = 0; i < q * 128; i++) {
            uint32_t ent = (sec * 128) + i;
            if (ent >= velhos + 2 && ent < novos + 2 && (le32(f + i * 4) & 0x0FFFFFFF)) {
                libera(f);
                erro_txt(msg, max, "la FAT de %s tiene basura después del final: no se toca", vol);
                return ERRO_FORMATO;
            }
        }
    }
    libera(f);
    uint32_t novo_tot = novos == maximo ? dados + novos * spc : inf.setores;
    po32(s + 32, novo_tot);
    if ((r = blocos_escrever(vol, 6, 1, s)) < 0 || (r = blocos_escrever(vol, 0, 1, s)) < 0) return r;
    uint32_t fsi = le16(s + 48);
    if (fsi && fsi < rsvd && blocos_ler(vol, fsi, 1, s) == 0 && le32(s) == 0x41615252 && le32(s + 488) != 0xFFFFFFFFu) {
        po32(s + 488, le32(s + 488) + (novos - velhos));
        blocos_escrever(vol, fsi, 1, s);
        if (fsi + 6 < rsvd) blocos_escrever(vol, fsi + 6, 1, s);
    }
    erro_txt(msg, max, "el FAT32 de %s ha crecido de %u a %u MB%s", vol, tot / 2048, novo_tot / 2048,
             novo_tot < inf.setores ? " (la FAT no da para más)" : "");
    registrar("formatar: %s FAT32 crece de %u a %u sectores", vol, tot, novo_tot);
    return 1;
}

uint32_t fs_tamanho(const char *vol, char *tipo, int max_tipo)
{
    uint8_t s[512 * 4];
    if (tipo && max_tipo) tipo[0] = 0;
    if (blocos_ler(vol, 0, 4, s) < 0) return 0;
    if (s[510] == 0x55 && s[511] == 0xAA && memcmp(s + 82, "FAT32   ", 8) == 0) {
        if (tipo) copia_texto(tipo, "FAT32", (size_t)max_tipo);
        return le32(s + 32);
    }
    const uint8_t *sb = s + 1024;
    if (sb[56] == 0x53 && sb[57] == 0xEF) {
        if (tipo) copia_texto(tipo, "ext", (size_t)max_tipo);
        return le32(sb + 4) * ((1024u << le32(sb + 24)) / 512);
    }
    return 0;
}

/* ------------------------------------------------------------ ext2, ext3 y ext4 (D622) */

static bool potencia(uint32_t g, uint32_t b) { while (g > 1 && g % b == 0) g /= b; return g == 1; }
static bool tem_super(uint32_t g) { return g == 0 || g == 1 || potencia(g, 3) || potencia(g, 5) || potencia(g, 7); }

/* CRC32c (Castagnoli, reflejado) para las sumas de metadata_csum de ext4: tabla la primera vez. */
static uint32_t tab_crc32c[256];
static uint32_t crc32c_f(uint32_t crc, const void *p, uint32_t n)
{
    if (!tab_crc32c[1]) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? (c >> 1) ^ 0x82F63B78u : c >> 1;
            tab_crc32c[i] = c;
        }
    }
    const uint8_t *b = p;
    while (n--) crc = tab_crc32c[(crc ^ *b++) & 0xFF] ^ (crc >> 8);
    return crc;
}
static uint32_t crc32c_u32(uint32_t crc, uint32_t x) { uint8_t b[4]; po32(b, x); return crc32c_f(crc, b, 4); }

typedef struct { uint32_t ini, n; } corrida_t;   /* un tramo contiguo de bloques */
#define CORRIDAS_MAX 32

typedef struct {
    uint32_t bs, spb, blocos, fdb, bpg, grupos, ipg, itb, gdt, rgdt, inodos;
    uint32_t tinode;         /* 128 (ext2, ext3) o 256 (ext4) */
    int      vers;           /* 2, 3 o 4 */
    bool     csum;           /* metadata_csum (ext4) */
    uint32_t semente;        /* crc32c(~0, uuid) */
    uint32_t jn, jdados, jmeta;   /* diario: bloques en total, de datos y de indirectos (ext3) */
    corrida_t cor[CORRIDAS_MAX];
    uint32_t ncor;
} ext_geo_t;

static uint32_t sobrecarga(const ext_geo_t *g, uint32_t grupo)
{
    return (tem_super(grupo) ? 1 + g->gdt + g->rgdt : 0) + 2 + g->itb;
}

/* Tamaño del diario como ext2fs_default_journal_size de e2fsprogs (en bloques del sistema de archivos), con tope
 * de 131072 bloques (4 extents de 32768 caben en el inodo, sin árbol de profundidad 1). */
static uint32_t tamanho_diario(uint32_t blocos)
{
    if (blocos < 2048) return 0;
    uint32_t j = blocos < 32768 ? 1024 : blocos < 256 * 1024 ? 4096 : blocos < 512 * 1024 ? 8192 :
                 blocos < 4096 * 1024 ? 16384 : blocos < 8192 * 1024 ? 32768 : blocos < 16384 * 1024 ? 65536 : 131072;
    return j;
}

static bool calcular_ext(uint32_t setores, int vers, ext_geo_t *g)
{
    memset(g, 0, sizeof *g);
    g->vers = vers;
    g->csum = vers == 4;
    g->tinode = vers == 4 ? 256 : 128;
    g->bs = setores >= 1048576 ? 4096 : 1024;   /* 512 MB o más: bloques de 4 KB */
    g->spb = g->bs / 512;
    g->blocos = setores / g->spb;
    g->fdb = g->bs == 1024 ? 1 : 0;
    g->bpg = 8 * g->bs;
    for (int volta = 0; volta < 3; volta++) {
        g->grupos = (g->blocos - g->fdb + g->bpg - 1) / g->bpg;
        uint32_t por_bloco = g->bs / g->tinode;
        /* un inodo cada 4 bloques de datos (ext2/ext3 como mke2fs con disco pequeño); ext4 (inodos de 256 bytes)
         * cada 8 con bloques de 1 KB para que las tablas no coman el 6 % del volumen */
        uint32_t total = g->blocos / (vers == 4 && g->bs == 1024 ? 8 : 4);
        g->ipg = (total + g->grupos - 1) / g->grupos;
        if (g->ipg < 16) g->ipg = 16;
        g->ipg = (g->ipg + por_bloco - 1) / por_bloco * por_bloco;
        g->ipg = (g->ipg + 7) / 8 * 8;
        if (g->ipg > g->bpg) g->ipg = g->bpg;
        g->itb = g->ipg * g->tinode / g->bs;
        g->gdt = (g->grupos * 32 + g->bs - 1) / g->bs;
        /* D397: resize_inode como mke2fs: bloques reservados en la tabla de grupos para poder crecer hasta
         * 1024 veces (con tope de 2^32 bloques); sin ellos, /home no se puede ampliar sin rehacerlo. */
        uint64_t maximo = (uint64_t)g->blocos * 1024;
        if (maximo > 0xFFFFFFFFull) maximo = 0xFFFFFFFFull;
        uint64_t gr_max = (maximo - g->fdb + g->bpg - 1) / g->bpg;
        uint64_t gdt_max = (gr_max * 32 + g->bs - 1) / g->bs;
        g->rgdt = gdt_max > g->gdt ? (uint32_t)(gdt_max - g->gdt) : 0;
        if (g->rgdt > g->bs / 4) g->rgdt = g->bs / 4;
        uint32_t ult = g->grupos - 1, ini = g->fdb + ult * g->bpg, tam = g->blocos - ini;
        if (g->grupos > 1 && tam < sobrecarga(g, ult) + 50) { g->blocos = ini; continue; }   /* el último grupo no da: fuera */
        break;
    }
    g->inodos = g->ipg * g->grupos;
    return g->grupos >= 1 && g->blocos - g->fdb >= sobrecarga(g, 0) + 16;
}

/* Bloques de indirectos que necesita un archivo de "n" bloques de datos con el mapa clásico (sin triple). */
static uint32_t indiretos_de(uint32_t n, uint32_t apb)
{
    if (n <= 12) return 0;
    uint32_t r = 1, resto = n - 12;
    if (resto <= apb) return r;
    resto -= apb;
    return r + 1 + (resto + apb - 1) / apb;
}

/* Coloca el diario (jn bloques en tramos contiguos) en el grupo del medio, tras la sobrecarga; "fim0" es el primer
 * bloque libre del grupo 0 (tras la raíz y lost+found). Si no cabe ahí, desde el grupo 0. false = no cabe. */
static bool colocar_diario(ext_geo_t *g, uint32_t fim0)
{
    uint32_t cand[2] = { g->grupos > 2 ? g->grupos / 2 : 0, 0 };
    for (int c = 0; c < 2; c++) {
        uint32_t gr = cand[c], resto = g->jn;
        g->ncor = 0;
        for (; gr < g->grupos && resto; gr++) {
            uint32_t ini = g->fdb + gr * g->bpg, fim = g->blocos - ini > g->bpg ? ini + g->bpg : g->blocos;
            uint32_t pri = ini + sobrecarga(g, gr);
            if (gr == 0) pri = fim0;
            if (pri >= fim) continue;
            uint32_t q = fim - pri > resto ? resto : fim - pri;
            if (g->ncor >= CORRIDAS_MAX) break;
            g->cor[g->ncor].ini = pri; g->cor[g->ncor].n = q; g->ncor++;
            resto -= q;
        }
        if (!resto) return true;
        if (cand[0] == 0) break;
    }
    return false;
}

/* El bloque físico del bloque "i" (lógico) del diario. */
static uint32_t fis_diario(const ext_geo_t *g, uint32_t i)
{
    for (uint32_t k = 0; k < g->ncor; k++) {
        if (i < g->cor[k].n) return g->cor[k].ini + i;
        i -= g->cor[k].n;
    }
    return 0;
}

static int escrever_bloco(const char *vol, const ext_geo_t *g, uint32_t b, const void *buf)
{
    return blocos_escrever(vol, b * g->spb, g->spb, buf);
}

static void bit(uint8_t *m, uint32_t i) { m[i / 8] |= (uint8_t)(1u << (i % 8)); }

#define FL_EXTENTS 0x80000u

/* Un inodo de carpeta con un solo bloque. Con extents (ext4) el bloque va en un extent dentro del inodo. */
static void inodo_pasta(const ext_geo_t *g, uint8_t *in, uint32_t modo, uint32_t links, uint32_t bloco, uint32_t agora)
{
    memset(in, 0, g->tinode);
    po16(in, modo);
    po32(in + 4, g->bs);
    po32(in + 8, agora); po32(in + 12, agora); po32(in + 16, agora);
    po16(in + 26, links);
    po32(in + 28, g->bs / 512);
    if (g->vers == 4) {
        po32(in + 32, FL_EXTENTS);
        po16(in + 40, 0xF30A); po16(in + 42, 1); po16(in + 44, 4); po16(in + 46, 0);
        po32(in + 52, 0); po16(in + 56, 1); po16(in + 58, 0); po32(in + 60, bloco);
    } else
        po32(in + 40, bloco);
}

/* D282: la carpeta raíz de lo que formatea SaguiOS es de sagui (un pendrive, /home,
 * los juegos: la persona escribe ahí), salvo las particiones del sistema
 * (configuración, aplicaciones, /tmp y /logs, que el kernel deja en 1777). */
static void dono_raiz(uint8_t *in, const char *rotulo)
{
    bool sistema = rotulo && (comeca_com(rotulo, "SAGUI-CONF") || comeca_com(rotulo, "SAGUI-APPS") ||
                              comeca_com(rotulo, "SAGUI-TMP") || comeca_com(rotulo, "SAGUI-LOGS"));
    uint32_t id = sistema ? 0 : 1000;
    po16(in + 2, id);
    po16(in + 24, id);
}

static void entrada_dir(uint8_t *e, uint32_t inodo, uint32_t rec, const char *nome)
{
    uint32_t n = (uint32_t)tam_texto(nome);
    po32(e, inodo); po16(e + 4, rec); e[6] = (uint8_t)n; e[7] = 2;   /* 2 = carpeta */
    memcpy(e + 8, nome, n);
}

/* La entrada de 12 bytes con la suma al final de un bloque de carpeta (metadata_csum). */
static void cauda_pasta(const ext_geo_t *g, uint8_t *b, uint32_t inodo)
{
    uint8_t *t = b + g->bs - 12;
    memset(t, 0, 12);
    po16(t + 4, 12);
    t[7] = 0xDE;
    uint32_t s = crc32c_u32(crc32c_u32(g->semente, inodo), 0);
    po32(t + 8, crc32c_f(s, b, g->bs - 12));
}

/* Remata un inodo ya montado: campos extra de los de 256 bytes y suma (metadata_csum). */
static void fechar_inodo(const ext_geo_t *g, uint8_t *in, uint32_t num, uint32_t agora)
{
    if (g->tinode > 128) {
        po16(in + 128, 32);       /* i_extra_isize */
        po32(in + 144, agora);    /* i_crtime */
    }
    if (g->csum) {
        po16(in + 0x7C, 0); po16(in + 0x82, 0);
        uint32_t s = crc32c_f(crc32c_u32(crc32c_u32(g->semente, num), le32(in + 100)), in, g->tinode);
        po16(in + 0x7C, s & 0xFFFF); po16(in + 0x82, s >> 16);
    }
}

/* D388: lo que escribirá fs_formatar_ext2 en una partición de "setores" (tablas de inodos y mapas). */
int fs_ext2_estimar_novo(uint32_t setores, fs_ext2_est_t *est)
{
    ext_geo_t g;
    memset(est, 0, sizeof *est);
    if (setores < 4096 || !calcular_ext(setores, 2, &g)) return ERRO_INVALIDO;
    est->grupos = g.grupos;
    est->mb = (uint32_t)((uint64_t)g.grupos * (g.itb + 2) * g.bs / 1048576);
    return 0;
}

/* El inodo 7 (resize_inode): archivo de 0100600 con un doble indirecto que apunta a los bloques reservados. */
static void inodo_resize(const ext_geo_t *g, uint8_t *in, uint32_t dind, uint32_t agora)
{
    uint32_t apb = g->bs / 4, nb = 0;
    for (uint32_t gr = 1; gr < g->grupos; gr++) if (tem_super(gr)) nb++;
    uint64_t tam = ((uint64_t)apb * apb + apb + 12) * g->bs;
    memset(in, 0, g->tinode);
    po16(in, 0x8180);
    po32(in + 4, (uint32_t)tam);
    po32(in + 8, agora); po32(in + 12, agora); po32(in + 16, agora);
    po16(in + 26, 1);
    po32(in + 28, (1 + g->rgdt * (1 + nb)) * g->spb);
    po32(in + 40 + 13 * 4, dind);
    po32(in + 108, (uint32_t)(tam >> 32));
}

/* El inodo 8 (diario): archivo de 0100600 con "jdados" bloques de datos; con extents un extent por tramo, y si no
 * mapa clásico (directos, indirecto simple y doble) cuyos bloques de mapa van tras los de datos. */
static void inodo_diario(const ext_geo_t *g, uint8_t *in, uint32_t agora)
{
    uint32_t apb = g->bs / 4;
    memset(in, 0, g->tinode);
    po16(in, 0x8180);
    po32(in + 4, g->jdados * g->bs);
    po32(in + 8, agora); po32(in + 12, agora); po32(in + 16, agora);
    po16(in + 26, 1);
    po32(in + 28, (g->jdados + g->jmeta) * g->spb);
    if (g->vers == 4) {
        uint32_t ne = 0, lg = 0;
        po32(in + 32, FL_EXTENTS);
        po16(in + 40, 0xF30A); po16(in + 44, 4);
        for (uint32_t k = 0; k < g->ncor; k++)
            for (uint32_t f = 0; f < g->cor[k].n; ) {
                uint32_t q = g->cor[k].n - f > 32768 ? 32768 : g->cor[k].n - f;
                uint8_t *e = in + 40 + 12 + 12 * ne++;
                po32(e, lg); po16(e + 4, q); po16(e + 6, 0); po32(e + 8, g->cor[k].ini + f);
                lg += q; f += q;
            }
        po16(in + 42, ne);
        return;
    }
    for (uint32_t i = 0; i < g->jdados && i < 12; i++) po32(in + 40 + 4 * i, fis_diario(g, i));
    uint32_t mapa = g->jdados;   /* siguiente bloque lógico de mapa */
    if (g->jdados > 12) po32(in + 40 + 12 * 4, fis_diario(g, mapa++));
    if (g->jdados > 12 + apb) po32(in + 40 + 13 * 4, fis_diario(g, mapa++));
}

/* Los bloques de mapa del diario de ext3 (indirecto simple, doble y los indirectos del doble). */
static int escrever_mapa_diario(const char *vol, const ext_geo_t *g)
{
    uint32_t apb = g->bs / 4, n = g->jdados, mapa = g->jdados;
    uint8_t *x = aloca_zerado(g->bs), *d = aloca_zerado(g->bs);
    int r = 0;
    if (!x || !d) { r = ERRO_SEM_MEMORIA; goto fim; }
    if (n > 12) {   /* indirecto simple: bloques 12 .. 12+apb-1 */
        for (uint32_t i = 0; i < apb && 12 + i < n; i++) po32(x + 4 * i, fis_diario(g, 12 + i));
        if ((r = escrever_bloco(vol, g, fis_diario(g, mapa++), x)) < 0) goto fim;
    }
    if (n > 12 + apb) {   /* doble indirecto: cada entrada es un indirecto con apb bloques */
        uint32_t base = 12 + apb, db = fis_diario(g, mapa++), k = 0;
        for (uint32_t ini = base; ini < n; ini += apb, k++) {
            memset(x, 0, g->bs);
            for (uint32_t i = 0; i < apb && ini + i < n; i++) po32(x + 4 * i, fis_diario(g, ini + i));
            uint32_t ib = fis_diario(g, mapa++);
            po32(d + 4 * k, ib);
            if ((r = escrever_bloco(vol, g, ib, x)) < 0) goto fim;
        }
        r = escrever_bloco(vol, g, db, d);
    }
fim:
    if (x) libera(x);
    if (d) libera(d);
    return r;
}

/* El superbloque del diario (JBD2 v2, todo en big endian), vacío: s_start = 0. */
static void super_diario(const ext_geo_t *g, uint8_t *b, const uint8_t *uuid)
{
    static const uint32_t cab[] = { 0xC03B3998u, 4, 0 };
    memset(b, 0, g->bs);
    for (int i = 0; i < 3; i++) { b[4 * i] = (uint8_t)(cab[i] >> 24); b[4 * i + 1] = (uint8_t)(cab[i] >> 16); b[4 * i + 2] = (uint8_t)(cab[i] >> 8); b[4 * i + 3] = (uint8_t)cab[i]; }
    uint32_t v[][2] = { { 12, g->bs }, { 16, g->jdados }, { 20, 1 }, { 24, 1 }, { 0x40, 1 } };
    for (int i = 0; i < 5; i++) { uint8_t *p = b + v[i][0]; p[0] = (uint8_t)(v[i][1] >> 24); p[1] = (uint8_t)(v[i][1] >> 16); p[2] = (uint8_t)(v[i][1] >> 8); p[3] = (uint8_t)v[i][1]; }
    memcpy(b + 48, uuid, 16);
}

/* El doble indirecto y los indirectos de los reservados del grupo 0: cada reservado lista sus copias en los
 * grupos con copia del superbloque (como ext2fs_create_resize_inode). */
static int escrever_resize(const char *vol, const ext_geo_t *g, uint32_t dind)
{
    uint32_t apb = g->bs / 4;
    uint8_t *d = aloca_zerado(g->bs), *x = aloca(g->bs);
    int r = 0;
    if (!d || !x) { r = ERRO_SEM_MEMORIA; goto fim; }
    for (uint32_t k = 0; k < g->rgdt && r == 0; k++) {
        uint32_t pos = g->gdt + k, pblk = g->fdb + 1 + pos, n = 0;
        po32(d + (pos % apb) * 4, pblk);
        memset(x, 0, g->bs);
        for (uint32_t gr = 1; gr < g->grupos; gr++)
            if (tem_super(gr)) po32(x + 4 * n++, g->fdb + gr * g->bpg + 1 + pos);
        r = escrever_bloco(vol, g, pblk, x);
    }
    if (r == 0) r = escrever_bloco(vol, g, dind, d);
fim:
    if (d) libera(d);
    if (x) libera(x);
    return r;
}

static int formatar_ext(const char *vol, const char *rotulo, int vers, fs_progresso_t prog, void *ctx, char *erro, int max)
{
    info_bloco_t inf;
    int r = blocos_info(vol, &inf);
    if (r < 0) { erro_txt(erro, max, "%s: %s", vol, nome_erro(r)); return r; }
    ext_geo_t g;
    const char *nome_fs = vers == 4 ? "ext4" : vers == 3 ? "ext3" : "ext2";
    uint32_t minimo = vers == 2 ? 4096 : 16384;   /* ext3/ext4: 8 MB, para que quepa el diario */
    if (inf.setores < minimo || !calcular_ext(inf.setores, vers, &g)) {
        erro_txt(erro, max, "%s es demasiado pequeña para %s (mínimo %u MB)", vol, nome_fs, minimo / 2048);
        return ERRO_INVALIDO;
    }
    uint32_t agora = hora_utc(NULL);
    uint8_t uuid[16];
    for (int i = 0; i < 4; i++) po32(uuid + 4 * i, aleatorio32());
    uuid[6] = (uint8_t)((uuid[6] & 0x0F) | 0x40);   /* UUID versión 4 */
    uuid[8] = (uint8_t)((uuid[8] & 0x3F) | 0x80);
    g.semente = crc32c_f(~0u, uuid, 16);

    /* Primeros bloques de grupo 0 y sitio del diario (ext3/ext4): se decide antes de escribir nada. */
    uint32_t it0 = g.fdb + 1 + g.gdt + g.rgdt + 2;
    uint32_t raiz_blk = it0 + g.itb, lf_blk = raiz_blk + 1, dind_blk = lf_blk + 1;
    uint32_t fim0 = (g.rgdt ? dind_blk : lf_blk) + 1;
    if (vers >= 3) {
        uint32_t apb = g.bs / 4, jn = tamanho_diario(g.blocos);
        if (jn > g.blocos / 8) jn = g.blocos / 8;
        for (;;) {
            g.jdados = jn;
            g.jmeta = vers == 3 ? indiretos_de(jn, apb) : 0;
            g.jn = g.jdados + g.jmeta;
            bool ok = jn >= 64 && colocar_diario(&g, fim0);
            if (ok && vers == 4) {   /* extents: como mucho 4 en el inodo */
                uint32_t ne = 0;
                for (uint32_t k = 0; k < g.ncor; k++) ne += (g.cor[k].n + 32767) / 32768;
                ok = ne <= 4;
            }
            if (ok) break;
            if (jn < 128) { erro_txt(erro, max, "%s: no hay sitio para el diario de %s", vol, nome_fs); return ERRO_INVALIDO; }
            jn /= 2;
        }
    }
    uint8_t *b = aloca(g.bs), *gdt = aloca_zerado(g.gdt * g.bs);
    if (!b || !gdt) { if (b) libera(b); if (gdt) libera(gdt); return ERRO_SEM_MEMORIA; }
    avisar(prog, ctx, 0);
    if (inf.trim == TRIM_SIM)   /* SSD: de cada grupo, solo los bloques de datos libres (fs_descartar_dados) */
        for (uint32_t gr = 0; gr < g.grupos; gr++) {
            uint32_t ini = g.fdb + gr * g.bpg, tam = g.blocos - ini > g.bpg ? g.bpg : g.blocos - ini;
            /* tras la tabla de inodos (y raíz, lost+found y, con resize_inode, su doble indirecto: D397) */
            uint32_t livre = ini + sobrecarga(&g, gr) + (gr == 0 ? (g.rgdt ? 3 : 2) : 0);
            if (livre < ini + tam) fs_descartar_dados(vol, livre * g.spb, (ini + tam) * g.spb);
        }

    /* Lo que delataba al volumen anterior: los primeros 4 KB. */
    if ((r = blocos_zerar(vol, 0, 8)) < 0) goto falha;

    uint32_t livres_tot = 0, inodos_livres_tot = 0;
    fs_zerar_t z;   /* D338: una cuenta para todas las tablas de inodos */
    memset(&z, 0, sizeof z);
    int pc_grupos = g.jn ? 60 : 80;
    for (uint32_t gr = 0; gr < g.grupos; gr++) {
        uint32_t ini = g.fdb + gr * g.bpg, tam = g.blocos - ini > g.bpg ? g.bpg : g.blocos - ini;
        uint32_t meta = tem_super(gr) ? 1 + g.gdt + g.rgdt : 0;
        uint32_t bb = ini + meta, ib = bb + 1, it = ib + 1, usados = sobrecarga(&g, gr);
        if (gr == 0) usados += g.rgdt ? 3 : 2;
        /* Los reservados de la tabla de grupos (resize_inode): a cero (el grupo 0 los rellena después) */
        if (g.rgdt && tem_super(gr) && (r = blocos_zerar(vol, (ini + 1 + g.gdt) * g.spb, g.rgdt * g.spb)) < 0) goto falha;
        /* Tabla de inodos a cero. */
        if ((r = zerar_com_progresso(vol, it * g.spb, g.itb * g.spb, NULL, NULL, 0, 0, &z)) < 0) goto falha;
        /* Mapa de bloques: la sobrecarga (y raíz y lost+found), el diario y el relleno tras el final del grupo. */
        memset(b, 0, g.bs);
        for (uint32_t i = 0; i < usados; i++) bit(b, i);
        for (uint32_t k = 0; k < g.ncor; k++)
            for (uint32_t i = 0; i < g.cor[k].n; i++) {
                uint32_t a = g.cor[k].ini + i;
                if (a >= ini && a < ini + tam) bit(b, a - ini);
            }
        uint32_t livres = 0;
        for (uint32_t i = 0; i < tam; i++) if (!(b[i / 8] & (1u << (i % 8)))) livres++;
        for (uint32_t i = tam; i < g.bs * 8; i++) bit(b, i);
        if ((r = escrever_bloco(vol, &g, bb, b)) < 0) goto falha;
        uint32_t soma_b = g.csum ? crc32c_f(g.semente, b, g.bs) : 0;
        /* Mapa de inodos: 1..11 en el grupo 0; relleno tras ipg. */
        memset(b, 0, g.bs);
        if (gr == 0) for (uint32_t i = 0; i < 11; i++) bit(b, i);
        for (uint32_t i = g.ipg; i < g.bs * 8; i++) bit(b, i);
        if ((r = escrever_bloco(vol, &g, ib, b)) < 0) goto falha;
        uint32_t soma_i = g.csum ? crc32c_f(g.semente, b, g.ipg / 8) : 0;
        uint32_t ilivres = g.ipg - (gr == 0 ? 11 : 0);
        uint8_t *d = gdt + gr * 32;
        po32(d, bb); po32(d + 4, ib); po32(d + 8, it);
        po16(d + 12, livres); po16(d + 14, ilivres); po16(d + 16, gr == 0 ? 2 : 0);
        if (g.csum) {
            po16(d + 0x18, soma_b); po16(d + 0x1A, soma_i);
            po16(d + 0x1C, ilivres);   /* itable_unused: los inodos sin usar al final de la tabla */
            uint8_t cero[2] = { 0, 0 };
            uint32_t c = crc32c_u32(g.semente, gr);
            c = crc32c_f(c, d, 0x1E);
            c = crc32c_f(c, cero, 2);
            po16(d + 0x1E, c & 0xFFFF);
        }
        livres_tot += livres;
        inodos_livres_tot += ilivres;
        avisar(prog, ctx, 5 + (int)((uint32_t)pc_grupos * (gr + 1) / g.grupos));
    }
    /* Raíz (inodo 2), resize_inode (7), diario (8) y lost+found (11): al comienzo de la tabla de inodos del grupo 0. */
    uint32_t nbi = (11 * g.tinode + g.bs - 1) / g.bs;
    uint8_t *tb = aloca_zerado(nbi * g.bs);
    if (!tb) { r = ERRO_SEM_MEMORIA; goto falha; }
    inodo_pasta(&g, tb + 1 * g.tinode, 040755, 3, raiz_blk, agora);
    dono_raiz(tb + 1 * g.tinode, rotulo);
    fechar_inodo(&g, tb + 1 * g.tinode, 2, agora);
    if (g.rgdt) { inodo_resize(&g, tb + 6 * g.tinode, dind_blk, agora); fechar_inodo(&g, tb + 6 * g.tinode, 7, agora); }
    if (g.jn) { inodo_diario(&g, tb + 7 * g.tinode, agora); fechar_inodo(&g, tb + 7 * g.tinode, 8, agora); }
    inodo_pasta(&g, tb + 10 * g.tinode, 040700, 2, lf_blk, agora);
    fechar_inodo(&g, tb + 10 * g.tinode, 11, agora);
    r = blocos_escrever(vol, it0 * g.spb, nbi * g.spb, tb);
    libera(tb);
    if (r < 0) goto falha;
    uint32_t cola = g.csum ? 12 : 0;
    memset(b, 0, g.bs);
    entrada_dir(b, 2, 12, ".");
    entrada_dir(b + 12, 2, 12, "..");
    entrada_dir(b + 24, 11, g.bs - 24 - cola, "lost+found");
    if (g.csum) cauda_pasta(&g, b, 2);
    if ((r = escrever_bloco(vol, &g, raiz_blk, b)) < 0) goto falha;
    memset(b, 0, g.bs);
    entrada_dir(b, 11, 12, ".");
    entrada_dir(b + 12, 2, g.bs - 12 - cola, "..");
    if (g.csum) cauda_pasta(&g, b, 11);
    if ((r = escrever_bloco(vol, &g, lf_blk, b)) < 0) goto falha;

    if (g.rgdt && (r = escrever_resize(vol, &g, dind_blk)) < 0) goto falha;

    /* El diario: se pone a cero entero (un resto de otro diario con la misma secuencia se reproduciría), con su
     * superbloque en el primer bloque y, en ext3, el mapa de indirectos tras los datos. */
    if (g.jn) {
        for (uint32_t k = 0; k < g.ncor && r == 0; k++)
            r = zerar_com_progresso(vol, g.cor[k].ini * g.spb, g.cor[k].n * g.spb, prog, ctx, 65 + (int)(25 * k / g.ncor),
                                    65 + (int)(25 * (k + 1) / g.ncor), &z);
        if (r < 0) goto falha;
        super_diario(&g, b, uuid);
        if ((r = escrever_bloco(vol, &g, fis_diario(&g, 0), b)) < 0) goto falha;
        if (vers == 3 && (r = escrever_mapa_diario(vol, &g)) < 0) goto falha;
    }

    /* Superbloque (y sus copias con la tabla de grupos en los grupos con copia). */
    uint8_t sb[1024];
    memset(sb, 0, sizeof sb);
    uint32_t compat = (g.rgdt ? 0x0010 : 0) | (vers >= 3 ? 0x0004 | 0x0008 | 0x0020 : 0);   /* diario, ext_attr, dir_index */
    uint32_t incompat = 0x0002 | (vers == 4 ? 0x0040 | 0x0200 : 0);                          /* filetype, extents, flex_bg */
    uint32_t rocompat = 0x0001 | 0x0002 | (vers == 4 ? 0x0008 | 0x0020 | 0x0040 | 0x0400 : 0);
    po32(sb + 0, g.inodos); po32(sb + 4, g.blocos); po32(sb + 8, 0);
    po32(sb + 12, livres_tot); po32(sb + 16, inodos_livres_tot);
    po32(sb + 20, g.fdb); po32(sb + 24, g.bs == 1024 ? 0 : 2); po32(sb + 28, g.bs == 1024 ? 0 : 2);
    po32(sb + 32, g.bpg); po32(sb + 36, g.bpg); po32(sb + 40, g.ipg);
    po32(sb + 44, 0); po32(sb + 48, agora);
    po16(sb + 52, 0); po16(sb + 54, 0xFFFF);
    po16(sb + 56, 0xEF53); po16(sb + 58, 1); po16(sb + 60, 1); po16(sb + 62, 0);
    po32(sb + 64, agora); po32(sb + 68, 0); po32(sb + 72, 0); po32(sb + 76, 1);
    po32(sb + 84, 11); po16(sb + 88, (uint16_t)g.tinode);
    po32(sb + 92, compat); po32(sb + 96, incompat); po32(sb + 100, rocompat);
    memcpy(sb + 104, uuid, 16);
    for (int i = 0; rotulo && rotulo[i] && i < 16; i++) sb[120 + i] = (uint8_t)rotulo[i];
    po32(sb + 264, agora);   /* s_mkfs_time */
    po16(sb + 206, g.rgdt);  /* s_reserved_gdt_blocks */
    if (vers >= 3) {
        po32(sb + 0xE0, 8);                                       /* s_journal_inum */
        for (int i = 0; i < 4; i++) po32(sb + 0xEC + 4 * i, aleatorio32());   /* s_hash_seed */
        sb[0xFC] = 1;                                              /* s_def_hash_version: half_md4 */
        sb[0xFD] = 1;                                              /* s_jnl_backup_type: copia de i_block */
        po32(sb + 0x160, 1);                                       /* s_flags: hash de carpetas con signo (x86) */
        /* s_jnl_blocks: i_block del inodo 8, su i_size_high y su i_size */
        uint8_t ij[256];
        inodo_diario(&g, ij, agora);
        memcpy(sb + 0x10C, ij + 40, 60);
        po32(sb + 0x10C + 60, le32(ij + 108));
        po32(sb + 0x10C + 64, le32(ij + 4));
    }
    if (vers == 4) {
        po16(sb + 0x15C, 32); po16(sb + 0x15E, 32);                /* min/want_extra_isize */
        sb[0x174] = 4;                                             /* s_log_groups_per_flex */
        sb[0x175] = 1;                                             /* s_checksum_type: crc32c */
    }
    for (uint32_t gr = g.grupos; gr-- > 0; ) {   /* la del grupo 0 la última */
        if (!tem_super(gr)) continue;
        uint32_t ini = g.fdb + gr * g.bpg;
        po16(sb + 90, gr);
        if (vers == 4) po32(sb + 0x3FC, crc32c_f(~0u, sb, 0x3FC));   /* cambia s_block_group_nr */
        if ((r = blocos_escrever(vol, (ini + 1) * g.spb, g.gdt * g.spb, gdt)) < 0) goto falha;
        if (gr == 0 && g.bs == 1024) r = blocos_escrever(vol, 2, 2, sb);
        else if (gr == 0) { memset(b, 0, g.bs); memcpy(b + 1024, sb, 1024); r = escrever_bloco(vol, &g, 0, b); }
        else { memset(b, 0, g.bs); memcpy(b, sb, 1024); r = escrever_bloco(vol, &g, ini, b); }
        if (r < 0) goto falha;
    }
    libera(b);
    libera(gdt);
    avisar(prog, ctx, 100);
    registrar("formatar: %s %s \"%s\", bloques de %u, %u bloques, %u grupos, %u inodos de %u bytes, diario de %u bloques; "
              "tablas de inodos: %u MB escritos, siempre, sin fiarse de lo que ya hubiera (D388, D622)", vol, nome_fs,
              rotulo ? rotulo : "", g.bs, g.blocos, g.grupos, g.inodos, g.tinode, g.jdados, z.escritos / 2048);
    return 0;
falha:
    libera(b);
    libera(gdt);
    erro_txt(erro, max, "error al escribir en %s: %s (el volumen queda sin formato válido)", vol, nome_erro(r));
    return r;
}

int fs_formatar_ext2(const char *vol, const char *rotulo, fs_progresso_t prog, void *ctx, char *erro, int max)
{
    return formatar_ext(vol, rotulo, 2, prog, ctx, erro, max);
}
int fs_formatar_ext3(const char *vol, const char *rotulo, fs_progresso_t prog, void *ctx, char *erro, int max)
{
    return formatar_ext(vol, rotulo, 3, prog, ctx, erro, max);
}
int fs_formatar_ext4(const char *vol, const char *rotulo, fs_progresso_t prog, void *ctx, char *erro, int max)
{
    return formatar_ext(vol, rotulo, 4, prog, ctx, erro, max);
}
