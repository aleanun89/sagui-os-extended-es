// SPDX-License-Identifier: GPL-2.0-or-later
/* aic8800_usbfs.c - el pincho Aicsemi AIC8800D80 («88M80») desde Linux, por usbfs y sin
 * driver ni root (D499). Usa el MISMO código que el kernel (kernel/rede/aic8800_logica.h):
 * sirve para comprobar en el pincho real, desde un Linux o WSL con el pincho enganchado,
 * lo que luego hace SaguiOS, y para dar un registro al depurador.
 *
 *   cc -O1 -Wall -o build/aic8800_usbfs tools/aic8800_usbfs.c
 *   aic8800_usbfs /dev/bus/usb/BBB/DDD cd                  1111:1111: la orden FD..F2
 *   aic8800_usbfs /dev/bus/usb/BBB/DDD chip                a69c:8d80: registro del chip
 *   aic8800_usbfs /dev/bus/usb/BBB/DDD carregar DIR        a69c:8d80: carga el firmware de DIR
 *   aic8800_usbfs /dev/bus/usb/BBB/DDD fmac                a69c:8d81: arranque FullMAC (MAC, versión)
 *   aic8800_usbfs /dev/bus/usb/BBB/DDD buscar              a69c:8d81: escaneo
 *
 * El permiso del fichero de /dev/bus/usb lo da una regla udev (docs/usb-real.md). */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <linux/usbdevice_fs.h>

#define AIC_LOG(...) printf(__VA_ARGS__)
#include "../kernel/rede/aic8800_logica.h"

static int fd = -1;
static unsigned ep_out = 0x01, ep_in = 0x82, ep_msg_out = 0, ep_msg_in = 0;
static int interface = 0;
static const char *dir_fw = ".";
static int detalhe;

static int u_bulk(unsigned ep, void *b, unsigned n, unsigned ms)
{
    struct usbdevfs_bulktransfer t = { .ep = ep, .len = n, .timeout = ms, .data = b };
    int r = ioctl(fd, USBDEVFS_BULK, &t);
    if (r < 0 && (errno == ETIMEDOUT)) return 0;
    return r;
}

static int es_enviar(void *c, const uint8_t *b, uint32_t n)
{
    (void)c;
    if (detalhe) { printf("  >> %u:", n); for (uint32_t i = 0; i < n && i < 24; i++) printf(" %02x", b[i]); printf("\n"); }
    int r = u_bulk(ep_msg_out ? ep_msg_out : ep_out, (void *)b, n, 2000);
    return r == (int)n ? 0 : -1;
}
/* Con dos endpoints de entrada (datos y mensajes), se miran los dos. */
static int es_receber(void *c, uint8_t *b, uint32_t max, uint32_t ms)
{
    (void)c;
    int r = 0;
    if (ep_msg_in) r = u_bulk(ep_msg_in, b, max, ms / 2 ? ms / 2 : 1);
    if (r == 0) r = u_bulk(ep_in, b, max, ep_msg_in ? (ms / 2 ? ms / 2 : 1) : ms);
    if (detalhe && r > 0) { printf("  << %d:", r); for (int i = 0; i < r && i < 32; i++) printf(" %02x", b[i]); printf("\n"); }
    return r;
}
static int es_ler(void *c, const char *nome, uint8_t **d, uint32_t *n)
{
    (void)c;
    char ruta[512];
    snprintf(ruta, sizeof ruta, "%s/%s", dir_fw, nome);
    FILE *f = fopen(ruta, "rb");
    if (!f) { printf("  falta %s\n", ruta); return -1; }
    fseek(f, 0, SEEK_END);
    long t = ftell(f);
    fseek(f, 0, SEEK_SET);
    *d = malloc(t > 0 ? (size_t)t : 1);
    *n = (uint32_t)fread(*d, 1, (size_t)t, f);
    fclose(f);
    return 0;
}
static void es_soltar(void *c, uint8_t *d) { (void)c; free(d); }
static void es_esperar(void *c, uint32_t ms) { (void)c; usleep(ms * 1000); }

static aic_t a;

/* Busca la interfaz ff/ff/ff y sus endpoints bulk en los descriptores (fichero de usbfs). */
static void ler_descritores(const char *ruta)
{
    uint8_t b[4096];
    int f = open(ruta, O_RDONLY);
    if (f < 0) return;
    int n = (int)read(f, b, sizeof b);
    close(f);
    if (n < 18) return;
    printf("dispositivo %04x:%04x\n", b[8] | b[9] << 8, b[10] | b[11] << 8);
    int vend = 0, outs = 0, ins = 0;
    for (int i = 18; i + 1 < n && b[i] >= 2; i += b[i]) {
        if (b[i + 1] == 4) {
            printf("  interfaz %u alt %u: %02x/%02x/%02x, %u endpoints\n", b[i + 2], b[i + 3], b[i + 5], b[i + 6], b[i + 7], b[i + 4]);
            vend = b[i + 3] == 0 && b[i + 5] == 0xFF && b[i + 6] == 0xFF && b[i + 7] == 0xFF;
            if (vend) { interface = b[i + 2]; outs = ins = 0; }
        } else if (b[i + 1] == 5) {
            unsigned ep = b[i + 2], atr = b[i + 3] & 3, mps = (unsigned)(b[i + 4] | b[i + 5] << 8);
            printf("    endpoint %02x %s %u\n", ep, atr == 2 ? "bulk" : atr == 3 ? "int" : atr == 1 ? "iso" : "ctl", mps);
            if (vend && atr == 2) {
                if (ep & 0x80) { if (ins++ == 0) ep_in = ep; else if (!ep_msg_in) ep_msg_in = ep; }
                else { if (outs++ == 0) ep_out = ep; else if (!ep_msg_out) ep_msg_out = ep; }
            }
        }
    }
    printf("  Wi-Fi: interfaz %d, datos %02x/%02x, mensajes %02x/%02x\n", interface, ep_out, ep_in, ep_msg_out, ep_msg_in);
}

static int cmd_cd(void)
{
    uint8_t cbw[31], csw[13];
    aic_cbw_troca(cbw, 7);
    if (u_bulk(0x01, cbw, 31, 2000) != 31) { printf("CBW no salió (%s)\n", strerror(errno)); return 1; }
    int r = u_bulk(0x81, csw, 13, 3000);
    printf("CSW: %d bytes, estado %d (el pincho debe desconectarse y volver como a69c:8d80)\n", r, r == 13 ? csw[12] : -1);
    return 0;
}

static void mostrar_ind(void *ctx, const aic_pacote_t *p)
{
    (void)ctx;
    if (p->tipo == AIC_USB_CFG_RESP) printf("  indicación %04x (tarea %u, %u bytes)\n", p->id, AIC_MSG_T(p->id), p->npar);
    else if (detalhe) printf("  paquete de tipo %02x, %u bytes\n", p->tipo, p->n);
}

static aic_fmac_t f;

static int cmd_fmac(void)
{
    if (aic_fmac_iniciar(&a, &f) < 0) {
        printf("FALLO en «%s»: %s (%u errores USB, %u sin respuesta)\n", a.passo, a.motivo, a.erros, a.sem_resposta);
        return 1;
    }
    printf("FullMAC: firmware «%s», LMAC %08x, PHY %08x, MAC %02x:%02x:%02x:%02x:%02x:%02x, interfaz %u, 5 GHz %s, "
           "hasta %u estaciones; calibración %08x %08x\n", f.fw, f.versao_lmac, f.versao_phy, f.mac[0], f.mac[1], f.mac[2],
           f.mac[3], f.mac[4], f.mac[5], f.vif, f.tem_5g ? "sí" : "no", f.max_sta, f.calib[0], f.calib[2]);
    return 0;
}

static int resultados;
static void ind_busca(void *ctx, const aic_pacote_t *p)
{
    aic_resultado_t r;
    if (!aic_resultado(p, &r)) { mostrar_ind(ctx, p); return; }
    char ssid[33] = "";
    for (uint32_t i = 36; i + 2 <= r.n; i += 2u + r.q[i + 1]) {
        if (i + 2u + r.q[i + 1] > r.n) break;
        if (r.q[i] == 0) {
            uint32_t k = r.q[i + 1] > 32 ? 32 : r.q[i + 1];
            for (uint32_t j = 0; j < k; j++) ssid[j] = (char)(r.q[i + 2 + j] >= 32 && r.q[i + 2 + j] < 127 ? r.q[i + 2 + j] : '?');
            ssid[k] = 0;
            break;
        }
    }
    resultados++;
    printf("  %02x:%02x:%02x:%02x:%02x:%02x  canal %2d  %4d dBm  «%s»\n", r.q[16], r.q[17], r.q[18], r.q[19], r.q[20], r.q[21],
           aic_canal_de(r.freq), r.rssi, ssid);
}

static int cmd_buscar(void)
{
    if (cmd_fmac()) return 1;
    static uint8_t par[AIC_SZ_SCANU_START], cfm[4];
    aic_montar_busca(par, f.vif, (const uint8_t *)"", 0);
    a.passo = "SCANU_START";
    if (aic_pedido_ind(&a, AIC_SCANU_START_REQ, AIC_TASK_SCANU, par, AIC_SZ_SCANU_START, AIC_SCANU_START_CFM, cfm, 3,
                       ind_busca, 0, 10000) < 0) {
        printf("FALLO en la búsqueda: %s\n", a.motivo);
        return 1;
    }
    printf("búsqueda hecha: estado %u, %u resultados según el firmware, %d vistos\n", cfm[1], cfm[2], resultados);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "uso: %s /dev/bus/usb/BBB/DDD cd|chip|carregar DIR|fmac|buscar [-v]\n", argv[0]); return 2; }
    for (int i = 3; i < argc; i++) if (!strcmp(argv[i], "-v")) detalhe = 1;
    fd = open(argv[1], O_RDWR);
    if (fd < 0) { perror(argv[1]); return 1; }
    ler_descritores(argv[1]);
    unsigned ifn = (unsigned)interface;
    /* Si un driver de Linux tiene la interfaz (usb-storage con el CD, aic_load_fw...), se suelta. */
    struct usbdevfs_ioctl sol = { .ifno = (int)ifn, .ioctl_code = USBDEVFS_DISCONNECT, .data = 0 };
    if (ioctl(fd, USBDEVFS_IOCTL, &sol) == 0) printf("  (la interfaz %u la tenía un driver de Linux: soltada)\n", ifn);
    if (ioctl(fd, USBDEVFS_CLAIMINTERFACE, &ifn) < 0) { perror("CLAIMINTERFACE"); return 1; }
    a.es = (aic_es_t){ 0, es_enviar, es_receber, es_ler, es_soltar, es_esperar };
    const char *c = argv[2];
    if (!strcmp(c, "cd")) return cmd_cd();
    if (!strcmp(c, "chip")) {
        if (aic_ler_chip(&a) < 0) { printf("FALLO: %s\n", a.motivo); return 1; }
        printf("chip: registro %08x, revisión %s (%02x)%s%s\n", a.reg_chip, aic_nome_rev(a.chip_id), a.chip_id,
               a.chip_h ? ", H" : "", a.mcu ? ", MCU" : "");
        return 0;
    }
    if (!strcmp(c, "carregar")) {
        if (argc > 3 && argv[3][0] != '-') dir_fw = argv[3];
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        int r = aic_carregar(&a);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double s = (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9;
        if (r < 0) { printf("FALLO en «%s»: %s (%u errores USB, %u sin respuesta)\n", a.passo, a.motivo, a.erros, a.sem_resposta); return 1; }
        printf("carga hecha en %.2f s: el pincho debe volver como a69c:8d81\n", s);
        return 0;
    }
    if (!strcmp(c, "fmac")) return cmd_fmac();
    if (!strcmp(c, "buscar")) return cmd_buscar();
    fprintf(stderr, "orden desconocida: %s\n", c);
    return 2;
}
