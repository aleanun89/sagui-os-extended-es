// SPDX-License-Identifier: GPL-2.0-or-later
/* bt_intel.c - firmware de los Bluetooth Intel (AX201 8087:0026, AX210 8087:0032 y familia), D516.
 * EXPERIMENTAL, sin probar en hardware. Ver bt_intel.h. Valores y orden de la secuencia tomados de iwmbtfw de
 * FreeBSD (usr.sbin/bluetooth/iwmbtfw, BSD-2-Clause) y contrastados con btintel de Linux; el código es propio. */
#include "bt_intel.h"

static char estado[96];
const char *bt_intel_estado(void) { return estado; }

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

bool bt_intel_eh(uint16_t vid, uint16_t pid)
{
    if (vid != BT_INTEL_VID) return false;
    switch (pid) {
    case 0x0a2b: case 0x0aaa:                           /* 8260, 8265 */
    case 0x0025: case 0x0026: case 0x0029:              /* 9260/9560, AX201 (CNVi), AX200 */
    case 0x0032: case 0x0033: case 0x0035: case 0x0036: /* AX210/AX211 y siguientes (TLV) */
        return true;
    default:
        return false;
    }
}

int bt_intel_versao(const uint8_t *r, int n, bt_intel_ver_t *v)
{
    memset(v, 0, sizeof *v);
    if (n < 1 || r[0] != 0) return -1;
    if (n == 10 && r[1] == 0x37) {   /* la clásica: hw_platform 0x37 y 9 bytes */
        v->hw_platform = r[1]; v->hw_variant = r[2]; v->hw_revision = r[3]; v->fw_variant = r[4];
        v->fw_revision = r[5]; v->fw_build_num = r[6]; v->fw_build_ww = r[7]; v->fw_build_yy = r[8]; v->fw_patch_num = r[9];
        v->operativo = v->fw_variant == BT_INTEL_FW_OPERATIVO;
        v->cargador = v->fw_variant == BT_INTEL_FW_CARGADOR;
        return 0;
    }
    v->tlv = true;
    int i = 1;
    while (n - i >= 2) {
        uint8_t t = r[i], l = r[i + 1];
        i += 2;
        if (l > n - i) return -1;
        const uint8_t *d = r + i;
        switch (t) {
        case 0x10: if (l == 4) v->cnvi_top = le32(d); break;
        case 0x11: if (l == 4) v->cnvr_top = le32(d); break;
        case 0x12: if (l == 4) v->cnvi_bt = le32(d); break;
        case 0x13: if (l == 4) v->cnvr_bt = le32(d); break;
        case 0x16: if (l == 2) v->dev_rev_id = bt_le16(d); break;
        case 0x1c: if (l == 1) v->img_type = d[0]; break;
        case 0x2e: if (l == 1) v->limited_cce = d[0]; break;
        case 0x2f: if (l == 1) v->sbe_type = d[0]; break;
        default: break;
        }
        i += l;
    }
    v->hw_platform = (uint8_t)(v->cnvi_bt >> 8);
    v->hw_variant = (uint8_t)((v->cnvi_bt >> 16) & 0x3f);
    if (v->hw_platform != 0x37 || !v->img_type) return -1;
    v->operativo = v->img_type == BT_INTEL_IMG_OPERATIVO;
    v->cargador = v->img_type == BT_INTEL_IMG_CARGADOR;
    return 0;
}

int bt_intel_boot(const uint8_t *r, int n, bt_intel_boot_t *b)
{
    memset(b, 0, sizeof *b);
    if (n < 23 || r[0] != 0) return -1;
    b->dev_revid = bt_le16(r + 4);
    b->secure_boot = r[6];
    b->limited_cce = r[21];
    return 0;
}

/* Escribe sin snprintf (la pila se compila también freestanding). */
static int pon(char *o, int k, int max, const char *s) { while (*s && k < max - 1) o[k++] = *s++; o[k] = 0; return k; }
static int pon_dec(char *o, int k, int max, unsigned v)
{
    char t[12];
    int j = 0;
    do { t[j++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (j && k < max - 1) o[k++] = t[--j];
    o[k] = 0;
    return k;
}
static int pon_hex4(char *o, int k, int max, unsigned v)
{
    static const char h[] = "0123456789abcdef";
    for (int s = 12; s >= 0 && k < max - 1; s -= 4) o[k++] = h[(v >> s) & 15];
    o[k] = 0;
    return k;
}

static uint16_t empacotar_top(uint32_t top)
{
    return (uint16_t)(((top & 0x0f000000u) >> 16) | ((top & 0x0000000fu) << 12) | ((top & 0x00000ff0u) >> 4));
}

int bt_intel_nome(const bt_intel_ver_t *v, const bt_intel_boot_t *b, const char *ext, int alternativo, char *out, int max)
{
    if (max < 40) return -1;
    int k = pon(out, 0, max, "intel/ibt-");
    if (v->tlv) {
        if (v->hw_variant < 0x17 || alternativo) return -1;
        k = pon_hex4(out, k, max, empacotar_top(v->cnvi_top));
        k = pon(out, k, max, "-");
        k = pon_hex4(out, k, max, empacotar_top(v->cnvr_top));
    } else if (v->hw_variant == 0x0b || v->hw_variant == 0x0c) {
        if (!b || alternativo) return -1;
        k = pon_dec(out, k, max, v->hw_variant);
        k = pon(out, k, max, "-");
        k = pon_dec(out, k, max, b->dev_revid);
    } else if (v->hw_variant >= 0x11 && v->hw_variant <= 0x14) {
        if (alternativo) {
            if (v->hw_variant != 0x13) return -1;
            k = pon(out, k, max, "19-0-4");   /* en linux-firmware todos los ibt-19-* son enlaces a este */
        } else {
            k = pon_dec(out, k, max, v->hw_variant);
            k = pon(out, k, max, "-");
            k = pon_dec(out, k, max, v->hw_revision);
            k = pon(out, k, max, "-");
            k = pon_dec(out, k, max, v->fw_revision);
        }
    } else return -1;
    k = pon(out, k, max, ".");
    pon(out, k, max, ext);
    return 0;
}

int bt_intel_sfi(const uint8_t *fw, int n, uint8_t hw_variant, uint8_t sbe_type)
{
    if (hw_variant <= 0x14) {
        if (n < BT_INTEL_RSA_TAM || le32(fw + 8) != 0x00010000u || sbe_type != 0) return -1;
        return BT_INTEL_RSA_TAM;
    }
    if (hw_variant < 0x17) return -1;
    int ini = BT_INTEL_RSA_TAM + BT_INTEL_ECDSA_TAM;
    if (n < ini || fw[BT_INTEL_RSA_TAM] != 0x06 || le32(fw + BT_INTEL_RSA_TAM + 8) != 0x00020000u || sbe_type > 1) return -1;
    return ini;
}

void bt_intel_frag_iniciar(bt_intel_frag_t *f, const uint8_t *fw, int n, int ini, uint8_t sbe_type)
{
    memset(f, 0, sizeof *f);
    f->fw = fw;
    f->n = n;
    f->ini = ini;
    f->sbe = sbe_type;
    f->pos = sbe_type ? BT_INTEL_RSA_TAM : 0;
}

/* La cabecera CSS: RSA (CSS 128, clave 128+128, 4 que se saltan, firma 128+128) o ECDSA (CSS 128, clave 96, firma 96). */
static const struct { uint8_t tipo; int tam; } rsa[] = { { 0, 128 }, { 3, 128 }, { 3, 128 }, { 0xff, 4 }, { 2, 128 }, { 2, 128 } };
static const struct { uint8_t tipo; int tam; } ecdsa[] = { { 0, 128 }, { 3, 96 }, { 2, 96 } };

int bt_intel_frag_seguinte(bt_intel_frag_t *f, uint8_t *tipo, const uint8_t **p, int *len)
{
    if (f->fase == 0) {
        int nk = f->sbe ? 3 : 6;
        while (f->k < nk) {
            uint8_t t = f->sbe ? ecdsa[f->k].tipo : rsa[f->k].tipo;
            int tam = f->sbe ? ecdsa[f->k].tam : rsa[f->k].tam;
            f->k++;
            if (t == 0xff) { f->pos += tam; continue; }
            *tipo = t; *p = f->fw + f->pos; *len = tam;
            f->pos += tam;
            return 1;
        }
        f->fase = 1;
        f->pos = f->ini;
        f->pronto = 0;
    }
    /* el búfer de órdenes: se acumulan órdenes HCI enteras y se mandan trozos de 252 o múltiplos de 4 */
    for (;;) {
        if (f->pronto >= 0xfc) {
            *tipo = 1; *p = f->fw + f->pos; *len = 0xfc;
            f->pos += 0xfc;
            f->pronto -= 0xfc;
            return 1;
        }
        if (f->pronto > 0 && f->pronto % 4 == 0 && f->fase == 2) {
            *tipo = 1; *p = f->fw + f->pos; *len = f->pronto;
            f->pos += f->pronto;
            f->pronto = 0;
            f->fase = 1;
            return 1;
        }
        f->fase = 1;
        int resto = f->n - f->pos - f->pronto;
        if (resto < 3) return 0;   /* lo que sobre (menos de una cabecera) no se manda, como iwmbtfw */
        const uint8_t *c = f->fw + f->pos + f->pronto;
        int tam = 3 + c[2];
        if (tam > resto) return -1;
        if (bt_le16(c) == 0xfc0e && c[2] >= 4) { f->boot_param = le32(c + 3); f->tem_boot_param = true; }
        f->pronto += tam;
        f->fase = 2;   /* ya se puede mandar lo acumulado si es múltiplo de 4 */
    }
}

int bt_intel_ddc_seguinte(const uint8_t *d, int n, int *pos, const uint8_t **p, int *len)
{
    int k = *pos;
    if (k >= n) return 0;
    int l = d[k] + 1;
    if (l < 3 || l > n - k) return -1;
    *p = d + k;
    *len = l;
    *pos = k + l;
    return 1;
}

/* ------------------------------------------------------------------ la carga por la plataforma */

#define T_ORDEN_MS   2000
#define T_DESCARGA_MS 5000
#define T_ARRANQUE_MS 3000

static bool viu_06, viu_02;

/* Manda una orden y espera su Command Complete (o un Command Status con error). ret = parámetros de retorno. */
static int ordem(const bt_plat_t *p, uint16_t op, const uint8_t *par, int n, uint8_t *ret, int *nret, bool por_bulk)
{
    uint8_t b[3 + 255], ev[260];
    if (n > 255) return -1;
    bt_poe16(b, op);
    b[2] = (uint8_t)n;
    if (n) memcpy(b + 3, par, (size_t)n);
    int r = por_bulk ? p->usb_bulk_salida(b, 3 + n) : p->enviar_cmd(b, 3 + n);
    if (r < 0) return -3;
    uint32_t fim = p->ms() + T_ORDEN_MS;
    while ((int32_t)(fim - p->ms()) > 0) {
        int e = p->evento_esperar(ev, sizeof ev, fim - p->ms());
        if (e < 0) return -3;
        if (e == 0) break;
        if (ev[0] == 0xff && e >= 3) { if (ev[2] == 0x06) viu_06 = true; if (ev[2] == 0x02) viu_02 = true; continue; }
        if (ev[0] == 0x0e && e >= 6 && bt_le16(ev + 3) == op) {
            int k = e - 5;
            if (ret && nret) { if (k > *nret) k = *nret; memcpy(ret, ev + 5, (size_t)k); *nret = k; }
            return 0;
        }
        if (ev[0] == 0x0f && e >= 6 && bt_le16(ev + 4) == op && ev[2] != 0) return -2;
    }
    return -1;
}

static bool esperar_vendor(const bt_plat_t *p, uint8_t codigo, uint32_t ms)
{
    uint8_t ev[260];
    uint32_t fim = p->ms() + ms;
    while ((codigo == 0x06 ? !viu_06 : !viu_02) && (int32_t)(fim - p->ms()) > 0) {
        int e = p->evento_esperar(ev, sizeof ev, fim - p->ms());
        if (e <= 0) break;
        if (ev[0] == 0xff && e >= 3) { if (ev[2] == 0x06) viu_06 = true; if (ev[2] == 0x02) viu_02 = true; }
    }
    return codigo == 0x06 ? viu_06 : viu_02;
}

static void ver_log(const char *quando, const bt_intel_ver_t *v)
{
    if (v->tlv)
        bt_log("[BT] Intel %s: TLV, cnvi_top %08x cnvr_top %08x cnvi_bt %08x (variante %02x), imagen %u (%s), sbe %u", quando, v->cnvi_top,
               v->cnvr_top, v->cnvi_bt, v->hw_variant, v->img_type, v->operativo ? "operativo" : v->cargador ? "cargador" : "?", v->sbe_type);
    else
        bt_log("[BT] Intel %s: plataforma %02x variante %02x rev %u, fw variante %02x (%s) rev %u, build %u semana %u año %u", quando,
               v->hw_platform, v->hw_variant, v->hw_revision, v->fw_variant, v->operativo ? "operativo" : v->cargador ? "cargador" : "?",
               v->fw_revision, v->fw_build_num, v->fw_build_ww, v->fw_build_yy);
}

static int ler_ficheiro(const bt_plat_t *p, const bt_intel_ver_t *v, const bt_intel_boot_t *b, const char *ext, const uint8_t **d, int *n, char *nome, int max)
{
    if (bt_intel_nome(v, b, ext, 0, nome, max) < 0) return -1;
    if (p->firmware(nome, d, n) == 0) return 0;
    char alt[48];
    if (bt_intel_nome(v, b, ext, 1, alt, sizeof alt) == 0 && p->firmware(alt, d, n) == 0) {
        bt_log("[BT] Intel: falta %s; se usa %s (en linux-firmware es el mismo)", nome, alt);
        bt_copia(nome, alt, max);
        return 0;
    }
    return -1;
}

static int falha(const char *t) { bt_copia(estado, t, sizeof estado); bt_log("[BT] Intel: %s", t); return -1; }

int bt_intel_cargar(const bt_plat_t *p)
{
    estado[0] = 0;
    if (!bt_intel_eh(p->usb_vid, p->usb_pid)) return 0;
    if (!p->evento_esperar || !p->usb_bulk_salida || !p->firmware || !p->firmware_liberar) return falha("la plataforma no sabe cargar firmware");
    viu_06 = viu_02 = false;
    uint8_t r[255];
    int nr = sizeof r;
    static const uint8_t ff = 0xff;
    if (ordem(p, 0xfc05, &ff, 1, r, &nr, false) < 0) return falha("no contesta a Read_Version (0xFC05)");
    bt_intel_ver_t v;
    if (bt_intel_versao(r, nr, &v) < 0) return falha("respuesta de Read_Version que no se entiende");
    ver_log("al enchufar", &v);
    if (v.operativo) { bt_copia(estado, "ya corría el firmware", sizeof estado); return 0; }
    if (!v.cargador) return falha("ni cargador ni operativo: no se sabe qué hacer");
    bt_intel_boot_t bp;
    memset(&bp, 0, sizeof bp);
    uint8_t sbe = 0;
    if (!v.tlv) {
        nr = sizeof r;
        if (ordem(p, 0xfc0d, NULL, 0, r, &nr, false) < 0 || bt_intel_boot(r, nr, &bp) < 0) return falha("no contesta a Read_Boot_Params (0xFC0D)");
        if (bp.limited_cce) return falha("cargador con «limited CCE»: método de carga no soportado");
    } else {
        if (v.limited_cce) return falha("cargador con «limited CCE»: método de carga no soportado");
        sbe = v.sbe_type;
    }
    char nome[48];
    const uint8_t *fw;
    int nfw;
    if (ler_ficheiro(p, &v, &bp, "sfi", &fw, &nfw, nome, sizeof nome) < 0) {
        char m[96];
        int k = pon(m, 0, sizeof m, "falta el firmware ");
        if (bt_intel_nome(&v, &bp, "sfi", 0, m + k, (int)sizeof m - k) < 0) pon(m, k, sizeof m, "(variante desconocida)");
        return falha(m);
    }
    int ini = bt_intel_sfi(fw, nfw, v.hw_variant, sbe);
    if (ini < 0) { p->firmware_liberar(fw); return falha("la cabecera del .sfi no cuadra con la variante"); }
    bt_log("[BT] Intel: se carga %s (%d bytes, cabecera %s)", nome, nfw, sbe ? "ECDSA" : "RSA");
    bt_intel_frag_t f;
    bt_intel_frag_iniciar(&f, fw, nfw, ini, sbe);
    uint8_t tipo;
    const uint8_t *q;
    int len, nfrag = 0, rr;
    uint32_t t0 = p->ms();
    while ((rr = bt_intel_frag_seguinte(&f, &tipo, &q, &len)) > 0) {
        uint8_t par[1 + 0xfc];
        par[0] = tipo;
        memcpy(par + 1, q, (size_t)len);
        nr = sizeof r;
        int e = ordem(p, 0xfc09, par, 1 + len, r, &nr, true);
        if (e < 0 || (nr > 0 && r[0] != 0)) {
            p->firmware_liberar(fw);
            char m[96];
            int k = pon(m, 0, sizeof m, "el cargador rechazó el fragmento ");
            k = pon_dec(m, k, sizeof m, (unsigned)nfrag);
            pon(m, k, sizeof m, e == -1 ? " (sin respuesta)" : " (error)");
            return falha(m);
        }
        nfrag++;
    }
    bool tem_bp = f.tem_boot_param;
    uint32_t boot_param = f.boot_param;
    p->firmware_liberar(fw);
    if (rr < 0) return falha("el búfer de órdenes del .sfi está mal");
    if (!tem_bp) return falha("el .sfi no trae la orden 0xFC0E (boot_param)");
    if (!esperar_vendor(p, 0x06, T_DESCARGA_MS)) return falha("sin el evento de descarga completa (0x06)");
    bt_log("[BT] Intel: %d fragmentos en %u ms; se reinicia en modo operativo (boot_param %08x)", nfrag, p->ms() - t0, boot_param);
    uint8_t rst[8] = { 0x00, 0x01, 0x00, 0x01, 0, 0, 0, 0 };
    for (int i = 0; i < 4; i++) rst[4 + i] = (uint8_t)(boot_param >> (8 * i));
    uint8_t b[11];
    bt_poe16(b, 0xfc01);
    b[2] = 8;
    memcpy(b + 3, rst, 8);
    if (p->enviar_cmd(b, 11) < 0) return falha("no se pudo mandar Intel_Reset (0xFC01)");
    if (!esperar_vendor(p, 0x02, T_ARRANQUE_MS)) return falha("el firmware no avisó de que arrancó (evento 0x02)");
    nr = sizeof r;
    if (ordem(p, 0xfc05, &ff, 1, r, &nr, false) == 0 && bt_intel_versao(r, nr, &v) == 0) ver_log("tras cargar", &v);
    /* DDC y máscara de eventos: si fallan se sigue (el controlador ya es operativo) */
    const uint8_t *ddc;
    int nddc;
    if (ler_ficheiro(p, &v, &bp, "ddc", &ddc, &nddc, nome, sizeof nome) == 0) {
        int pos = 0, nreg = 0, err = 0;
        while ((rr = bt_intel_ddc_seguinte(ddc, nddc, &pos, &q, &len)) > 0) {
            nr = sizeof r;
            if (ordem(p, 0xfc8b, q, len, r, &nr, false) < 0) { err++; break; }
            nreg++;
        }
        p->firmware_liberar(ddc);
        bt_log("[BT] Intel: %s: %d registros DDC%s", nome, nreg, err || rr < 0 ? " (con errores: se sigue)" : "");
    } else bt_log("[BT] Intel: sin el .ddc: se sigue sin configuración");
    static const uint8_t mascara[8] = { 0x87, 0x0c, 0, 0, 0, 0, 0, 0 };
    nr = sizeof r;
    ordem(p, 0xfc52, mascara, 8, r, &nr, false);
    bt_copia(estado, "firmware cargado", sizeof estado);
    return 1;
}
