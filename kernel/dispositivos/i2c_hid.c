// SPDX-License-Identifier: GPL-3.0-only
/* i2c_hid.c - paneles táctiles por I2C-HID en los portátiles con Intel LPSS (D514).
 *
 * Desde ~2017 el panel táctil de casi todos los portátiles ya no va por PS/2 sino por I2C: el
 * firmware lo declara en ACPI como PNP0C50 («HID over I2C»), con su dirección I2C y el controlador
 * en el _CRS (I2cSerialBus), la interrupción por un pin del GPIO (GpioInt) y, en el _DSM, el registro
 * del descriptor HID. El controlador es un DesignWare I2C dentro del LPSS del PCH (PCI 0:15.x, clase
 * 0x0C80). Aquí, por fases:
 *
 *   1. ACPI (desde la tarea de uACPI, i2c_hid_acpi): los PNP0C50 presentes, su _CRS, su _DSM, el
 *      controlador por la ruta del I2cSerialBus y su _ADR (dispositivo y función en el bus 0), las
 *      cuentas del reloj del firmware (FMCN, SSCN) y _PS0 del controlador y del panel.
 *   2. El controlador (tarea «i2c-hid»): se comprueba que el PCI es un LPSS I2C de Intel conocido, se
 *      pasa a D0, se saca del reinicio del LPSS, se comprueba que es un DesignWare (IC_COMP_TYPE) y se
 *      programa como maestro a 400 kHz (o a 100 kHz si no hay cuentas fiables), sin interrupciones.
 *   3. HID over I2C: descriptor HID, encendido (SET_POWER), reinicio (RESET) y descriptor de informe.
 *   4. Si el descriptor tiene un panel de precisión, se le pide el modo 3 (SET_REPORT del Feature
 *      «Input Mode») y sus cuadros van a los gestos de painel.c (los mismos de los paneles PS/2: mover,
 *      tocar = clic, dos dedos = rueda); si no, el modo ratón (informes relativos).
 *   5. Por sondeo: cada 10 ms se lee el registro de entrada (sin la interrupción del GPIO); sin nada
 *      que leer durante un rato, cada 40 ms.
 *
 * Seguridad: solo se escribe en registros tras comprobar el PCI (fabricante, clase y modelo de la
 * tabla) y el tipo del DesignWare; toda espera tiene plazo (TSC); si algo falla, se deja el
 * controlador parado y el sistema sigue sin el panel (el ratón PS/2 y el USB, como siempre). Nada de
 * esto toca discos ni vídeo. El diagnóstico va al registro con «[I2CHID]». */
#include "i2c_hid.h"
#include "uacpi_sagui.h"
#include "dw_i2c_logica.h"
#include "i2c_hid_logica.h"
#include "console.h"
#include "cpu.h"
#include "memoria.h"
#include "mouse.h"
#include "painel.h"
#include "paginacao.h"
#include "pci.h"
#include "pci_realoc.h"
#include "prazo.h"
#include "processo.h"
#include "relogio.h"
#include "texto.h"

#define ALVOS_MAX 4

typedef struct {
    char     caminho[48];       /* nodo ACPI del panel */
    char     hid[16];           /* _HID (p. ej. SYNA2393, ELAN2097) */
    uint16_t end;               /* dirección I2C de 7 bits */
    uint32_t vel;               /* velocidad del _CRS (Hz) */
    char     ctrl[48];          /* ruta del controlador (I2cSerialBus) */
    bool     gpio; uint16_t gpio_pino; char gpio_ctrl[32]; uint8_t gpio_nivel, gpio_pol;
    bool     irq; uint32_t irq_num;
    uint16_t reg_desc; bool dsm;
    bool     pci; uint8_t bus, disp, fun;
    bool     fmcn, sscn; uint32_t fs_h, fs_l, fs_hold, ss_h, ss_l, ss_hold;
} alvo_t;

static alvo_t alvos[ALVOS_MAX];
static int    n_alvos;
static char   estado[64] = "sin buscar";

const char *i2c_hid_estado(void) { return estado; }

/* ------------------------------------------------------------ 1. ACPI */

static void nome_no(uacpi_namespace_node *no, char *s, uint32_t max)
{
    const char *n = uacpi_namespace_node_generate_absolute_path(no);
    txt_copia_n(s, n ? n : "?", max);
    if (n) uacpi_free_absolute_path(n);
}

static uacpi_iteration_decision recurso(void *u, uacpi_resource *r)
{
    alvo_t *a = u;
    if (r->type == UACPI_RESOURCE_TYPE_SERIAL_I2C_CONNECTION && !a->end) {
        uacpi_resource_i2c_connection *c = &r->i2c_connection;
        a->end = c->slave_address;
        a->vel = c->connection_speed;
        if (c->addressing_mode != UACPI_I2C_7BIT) a->end = 0xFFFF;   /* 10 bits: no soportado */
        txt_copia_n(a->ctrl, c->common.source.string ? c->common.source.string : "", sizeof a->ctrl);
    } else if (r->type == UACPI_RESOURCE_TYPE_GPIO_CONNECTION && !a->gpio &&
               r->gpio_connection.type == UACPI_GPIO_CONNECTION_INTERRUPT) {
        uacpi_resource_gpio_connection *g = &r->gpio_connection;
        a->gpio = true;
        a->gpio_pino = g->pin_table_length ? g->pin_table[0] : 0xFFFF;
        a->gpio_nivel = g->intr.triggering;
        a->gpio_pol = g->intr.polarity;
        txt_copia_n(a->gpio_ctrl, g->source.string ? g->source.string : "", sizeof a->gpio_ctrl);
    } else if (r->type == UACPI_RESOURCE_TYPE_EXTENDED_IRQ && !a->irq && r->extended_irq.num_irqs) {
        a->irq = true;
        a->irq_num = r->extended_irq.irqs[0];
    }
    return UACPI_ITERATION_DECISION_CONTINUE;
}

/* _DSM de HID over I2C: GUID 3CDFF6F7-4267-4555-AD05-B30A3D8938DE, revisión 1, función 1 = el registro
 * del descriptor HID. */
static bool dsm_descritor(uacpi_namespace_node *no, uint16_t *reg)
{
    static const uint8_t guid[16] = { 0xF7, 0xF6, 0xDF, 0x3C, 0x67, 0x42, 0x55, 0x45,
                                      0xAD, 0x05, 0xB3, 0x0A, 0x3D, 0x89, 0x38, 0xDE };
    uacpi_data_view v;
    v.const_bytes = guid;
    v.length = sizeof guid;
    uacpi_object_array vazio = { UACPI_NULL, 0 };
    uacpi_object *a[4];
    a[0] = uacpi_object_create_buffer(v);
    a[1] = uacpi_object_create_integer(1);
    a[2] = uacpi_object_create_integer(1);
    a[3] = uacpi_object_create_package(vazio);
    bool ok = false;
    if (a[0] && a[1] && a[2] && a[3]) {
        uacpi_object_array args = { a, 4 };
        uacpi_object *ret = UACPI_NULL;
        uacpi_status r = uacpi_eval(no, "_DSM", &args, &ret);
        uacpi_u64 x;
        if (r == UACPI_STATUS_OK && ret && uacpi_object_get_integer(ret, &x) == UACPI_STATUS_OK && x && x < 0x10000) {
            *reg = (uint16_t)x;
            ok = true;
        } else if (r != UACPI_STATUS_OK) {
            klog("[I2CHID] _DSM: %s\n", uacpi_status_to_string(r));
        }
        if (ret) uacpi_object_unref(ret);
    }
    for (int i = 0; i < 4; i++) if (a[i]) uacpi_object_unref(a[i]);
    return ok;
}

/* Package { HCNT, LCNT, SDA_HOLD } de FMCN o SSCN. */
static bool cuentas_acpi(uacpi_namespace_node *ctrl, const char *m, uint32_t *h, uint32_t *l, uint32_t *hold)
{
    uacpi_object *o = UACPI_NULL;
    if (uacpi_eval_simple_package(ctrl, m, &o) != UACPI_STATUS_OK || !o) return false;
    uacpi_object_array arr;
    bool ok = false;
    if (uacpi_object_get_package(o, &arr) == UACPI_STATUS_OK && arr.count >= 2) {
        uacpi_u64 v[3] = { 0, 0, 0 };
        ok = true;
        for (uacpi_size i = 0; i < arr.count && i < 3; i++)
            if (uacpi_object_get_integer(arr.objects[i], &v[i]) != UACPI_STATUS_OK) ok = false;
        if (ok) { *h = (uint32_t)v[0]; *l = (uint32_t)v[1]; *hold = (uint32_t)v[2]; }
    }
    uacpi_object_unref(o);
    return ok;
}

static void ps0(uacpi_namespace_node *no, const char *quem)
{
    uacpi_status r = uacpi_execute_simple(no, "_PS0");
    if (r != UACPI_STATUS_NOT_FOUND)
        klog("[I2CHID] %s: _PS0 %s\n", quem, r == UACPI_STATUS_OK ? "ok" : uacpi_status_to_string(r));
}

static void controlador(alvo_t *a)
{
    uacpi_namespace_node *ctrl = UACPI_NULL;
    if (!a->ctrl[0] || uacpi_namespace_node_find(UACPI_NULL, a->ctrl, &ctrl) != UACPI_STATUS_OK || !ctrl) {
        klog("[I2CHID] %s: el controlador \"%s\" no esta en el espacio de nombres\n", a->caminho, a->ctrl);
        return;
    }
    uacpi_u64 adr = 0;
    if (uacpi_eval_adr(ctrl, &adr) != UACPI_STATUS_OK) {
        klog("[I2CHID] %s: sin _ADR (controlador en modo ACPI, sin PCI: no soportado)\n", a->ctrl);
        return;
    }
    /* el padre tiene que ser el puente raíz (el LPSS está en el bus del PCH) */
    uacpi_namespace_node *pai = uacpi_namespace_node_parent(ctrl);
    static const char *const raizes[] = { "PNP0A08", "PNP0A03", UACPI_NULL };
    if (!pai || !uacpi_device_matches_pnp_id(pai, raizes)) {
        klog("[I2CHID] %s: el padre no es un puente raiz PCI: no soportado\n", a->ctrl);
        return;
    }
    uacpi_u64 bbn = 0;
    if (uacpi_eval_simple_integer(pai, "_BBN", &bbn) != UACPI_STATUS_OK) bbn = 0;
    a->bus = (uint8_t)bbn;
    a->disp = (uint8_t)((adr >> 16) & 0x1F);
    a->fun = (uint8_t)(adr & 7);
    a->pci = true;
    a->fmcn = cuentas_acpi(ctrl, "FMCN", &a->fs_h, &a->fs_l, &a->fs_hold);
    a->sscn = cuentas_acpi(ctrl, "SSCN", &a->ss_h, &a->ss_l, &a->ss_hold);
    ps0(ctrl, a->ctrl);
}

static uacpi_iteration_decision achar(void *u, uacpi_namespace_node *no, uacpi_u32 prof)
{
    (void)u; (void)prof;
    if (n_alvos >= ALVOS_MAX) return UACPI_ITERATION_DECISION_BREAK;
    alvo_t *a = &alvos[n_alvos];
    memset(a, 0, sizeof *a);
    nome_no(no, a->caminho, sizeof a->caminho);
    uacpi_id_string *id = UACPI_NULL;
    if (uacpi_eval_hid(no, &id) == UACPI_STATUS_OK && id) {
        txt_copia_n(a->hid, id->value, sizeof a->hid);
        uacpi_free_id_string(id);
    } else txt_copia_n(a->hid, "?", sizeof a->hid);
    uacpi_resources *rs = UACPI_NULL;
    if (uacpi_get_current_resources(no, &rs) == UACPI_STATUS_OK && rs) {
        uacpi_for_each_resource(rs, recurso, a);
        uacpi_free_resources(rs);
    }
    a->dsm = dsm_descritor(no, &a->reg_desc);
    klog("[I2CHID] %s (%s): I2C 0x%02x a %u Hz en %s; %s pin %u de %s (%s, %s); IRQ %s %u; descriptor HID en %s0x%04x\n",
         a->caminho, a->hid, a->end, a->vel, a->ctrl[0] ? a->ctrl : "?",
         a->gpio ? "GpioInt" : "sin GpioInt", a->gpio_pino, a->gpio_ctrl[0] ? a->gpio_ctrl : "-",
         a->gpio_nivel ? "flanco" : "nivel", a->gpio_pol ? "activo bajo" : "activo alto",
         a->irq ? "" : "(ninguna)", a->irq_num, a->dsm ? "" : "(sin _DSM) ", a->reg_desc);
    if (!a->end || a->end > 0x7F) {
        klog("[I2CHID] %s: sin I2cSerialBus de 7 bits: se ignora\n", a->caminho);
        return UACPI_ITERATION_DECISION_CONTINUE;
    }
    controlador(a);
    if (a->pci)
        klog("[I2CHID] %s: controlador PCI %02x:%02x.%u; FMCN %s (%u/%u/%u), SSCN %s (%u/%u/%u)\n", a->ctrl, a->bus,
             a->disp, a->fun, a->fmcn ? "si" : "no", a->fs_h, a->fs_l, a->fs_hold, a->sscn ? "si" : "no", a->ss_h,
             a->ss_l, a->ss_hold);
    if (!a->pci) return UACPI_ITERATION_DECISION_CONTINUE;
    ps0(no, a->caminho);
    n_alvos++;
    return UACPI_ITERATION_DECISION_CONTINUE;
}

static void tarefa(void *arg);

void i2c_hid_acpi(void)
{
    static const char *const ids[] = { "PNP0C50", "ACPI0C50", UACPI_NULL };
    n_alvos = 0;
    uacpi_find_devices_at(uacpi_namespace_root(), ids, achar, UACPI_NULL);
    if (!n_alvos) {
        snformatar(estado, sizeof estado, "ningun PNP0C50 usable en ACPI");
        klog("[I2CHID] %s\n", estado);
        return;
    }
    snformatar(estado, sizeof estado, "%d dispositivo(s) en ACPI; iniciando", n_alvos);
    tarefa_kernel("i2c-hid", tarefa, UACPI_NULL);
}

/* ------------------------------------------------------------ 2. el controlador */

/* LPSS I2C de Intel conocidos (fabricante 8086, clase 0x0C80). Solo con estos se escriben registros. */
static const uint16_t modelos[] = {
    0x9D60, 0x9D61, 0x9D62, 0x9D63, 0x9D64, 0x9D65,               /* Sunrise Point-LP (Skylake/Kaby Lake U) */
    0xA160, 0xA161, 0xA162, 0xA163,                               /* Sunrise Point-H */
    0x9DE8, 0x9DE9, 0x9DEA, 0x9DEB, 0x9DC5, 0x9DC6,               /* Cannon Point-LP (Whiskey Lake) */
    0x02E8, 0x02E9, 0x02EA, 0x02EB, 0x02C5, 0x02C6,               /* Comet Lake-LP */
    0x34E8, 0x34E9, 0x34EA, 0x34EB, 0x34C5, 0x34C6,               /* Ice Lake-LP */
    0xA0E8, 0xA0E9, 0xA0EA, 0xA0EB, 0xA0C5, 0xA0C6,               /* Tiger Lake-LP */
    0x43E8, 0x43E9, 0x43EA, 0x43EB, 0x43AD, 0x43AE,               /* Tiger Lake-H */
    0x4DE8, 0x4DE9, 0x4DEA, 0x4DEB, 0x4DC5, 0x4DC6,               /* Jasper Lake */
    0x51E8, 0x51E9, 0x51EA, 0x51EB, 0x51C5, 0x51C6, 0x51D8, 0x51D9, /* Alder Lake-P */
};

#define LPSS_PRIV          0x200
#define LPSS_PRIV_RESETS   (LPSS_PRIV + 0x04)
#define LPSS_PRIV_REMAP_LO (LPSS_PRIV + 0x40)
#define LPSS_PRIV_REMAP_HI (LPSS_PRIV + 0x44)
#define LPSS_PRIV_CAPS     (LPSS_PRIV + 0xFC)
#define LPSS_RESETS_FUNC   0x3
#define LPSS_RESETS_IDMA   0x4

typedef struct {
    volatile uint8_t *regs;
    prazo_t prazo;
} mmio_t;

static mmio_t   mm;
static dw_i2c_t bus;
static alvo_t  *alvo;
static uint32_t erros_i2c, abortos_i2c;

static uint32_t mm_ler(void *c, uint32_t r) { return *(volatile uint32_t *)(((mmio_t *)c)->regs + r); }
static void mm_escrever(void *c, uint32_t r, uint32_t v) { *(volatile uint32_t *)(((mmio_t *)c)->regs + r) = v; }
static bool mm_vencido(void *c) { return prazo_vencido(&((mmio_t *)c)->prazo); }

static void dormir_ms(uint32_t ms)
{
    uint32_t t = (ms * TIQUES_POR_SEGUNDO + 999) / 1000;
    int_desliga();
    processo_atual()->acordar_em = relogio_tiques() + (t ? t : 1);
    bloquear(&alvos);
    ceder();
    processo_atual()->acordar_em = 0;
    int_liga();
}

static bool modelo_conhecido(uint16_t m)
{
    for (uint32_t i = 0; i < sizeof modelos / sizeof modelos[0]; i++)
        if (modelos[i] == m) return true;
    return false;
}

/* Una transferencia con plazo: escribir y/o leer, siempre con las interrupciones encendidas (D514, tras el
 * cuelgue en el portátil: nada con ellas apagadas más de 1 ms). Las del sondeo caben enteras en la cola; en
 * las más largas (el descriptor de informe), si la tarea pierde la CPU con la cola de transmisión vacía, el
 * DesignWare mantiene el reloj bajo hasta la siguiente orden (sin parada no suelta el bus); quien llama
 * comprueba lo leído y repite si hace falta. */
static int xfer(const uint8_t *esc, int nesc, uint8_t *lei, int nler)
{
    uint32_t bits = (uint32_t)(nesc + nler + 2) * 9;
    uint32_t ms = bits / 50 + 20;   /* a 100 kHz, bits/100 ms; el doble y 20 ms de margen */
    mm.prazo = prazo_ms(ms);
    int r = dw_transferir(&bus, alvo->end, esc, nesc, lei, nler);
    if (r) {
        erros_i2c++;
        if (r == DW_ERRO_ABORT) abortos_i2c++;
    }
    return r;
}

static const char *erro_txt(int r)
{
    return r == DW_ERRO_PRAZO ? "sin terminar a tiempo" : r == DW_ERRO_ABORT ? "abortada" :
           r == DW_ERRO_OCUPADO ? "controlador ocupado" : r ? "argumentos" : "ok";
}

static bool controlador_iniciar(alvo_t *a)
{
    pci_disp_t d;
    memset(&d, 0, sizeof d);
    d.barramento = a->bus; d.dispositivo = a->disp; d.funcao = a->fun;
    uint32_t id = pci_le32(&d, 0x00), cls = pci_le32(&d, 0x08);
    d.fabricante = (uint16_t)id; d.modelo = (uint16_t)(id >> 16);
    if (d.fabricante != 0x8086 || (cls >> 16) != 0x0C80) {
        klog("[I2CHID] %02x:%02x.%u es %04x:%04x clase %06x: no es un LPSS I2C de Intel\n", a->bus, a->disp, a->fun,
             d.fabricante, d.modelo, cls >> 8);
        return false;
    }
    if (!modelo_conhecido(d.modelo)) {
        klog("[I2CHID] %02x:%02x.%u: LPSS 8086:%04x no esta en la tabla de modelos probados: no se toca (D514)\n",
             a->bus, a->disp, a->fun, d.modelo);
        return false;
    }
    /* D0 por la capacidad de energía del PCI (si el firmware lo dejó en D3) */
    uint32_t st = pci_le32(&d, 0x04);
    if (st & (1u << 20)) {
        uint8_t p = (uint8_t)(pci_le32(&d, 0x34) & 0xFC);
        for (int i = 0; p && i < 48; i++) {
            uint32_t cap = pci_le32(&d, p);
            if ((cap & 0xFF) == 1) {
                uint32_t pm = pci_le32(&d, (uint8_t)(p + 4));
                if (pm & 3) {
                    /* D514: el paso D3hot -> D0 sin No_Soft_Reset (PMCSR bit 3) reinicia la función y borra
                     * sus BAR y el registro de órdenes (U7411: «BAR0 sin direccion» tras pasar a D0). Como
                     * pci_save_state/pci_restore_state de Linux (drivers/pci/pci.c): se guardan antes y se
                     * vuelven a escribir si se han perdido. */
                    uint32_t guarda[6], cmd0 = pci_le32(&d, 0x04), irq0 = pci_le32(&d, 0x3C);
                    for (int k = 0; k < 6; k++) guarda[k] = pci_le32(&d, (uint8_t)(0x10 + 4 * k));
                    klog("[I2CHID] %02x:%02x.%u estaba en D%u (PMCSR %x, BAR0 %x:%x): pasa a D0\n", a->bus, a->disp,
                         a->fun, pm & 3, pm, guarda[1], guarda[0]);
                    pci_escreve32(&d, (uint8_t)(p + 4), pm & ~3u);
                    dormir_ms(20);
                    if ((pci_le32(&d, 0x10) & ~0xFu) == 0 && (guarda[0] & ~0xFu)) {
                        for (int k = 0; k < 6; k++) pci_escreve32(&d, (uint8_t)(0x10 + 4 * k), guarda[k]);
                        pci_escreve32(&d, 0x3C, irq0);
                        pci_escreve32(&d, 0x04, cmd0);
                        klog("[I2CHID] el paso a D0 borro las BAR (sin No_Soft_Reset): restauradas (BAR0 %x:%x)\n",
                             pci_le32(&d, 0x14), pci_le32(&d, 0x10));
                    }
                }
                break;
            }
            p = (uint8_t)((cap >> 8) & 0xFC);
        }
    }
    uint32_t b0 = pci_le32(&d, 0x10);
    if (b0 & 1) { klog("[I2CHID] BAR0 es de E/S: no es un LPSS\n"); return false; }
    fis_t fis = b0 & ~0xFu;
    if ((b0 & 6) == 4) fis |= (fis_t)pci_le32(&d, 0x14) << 32;
    if (!fis) fis = pci_realoc_bar_atribuir(&d, 0, "i2c-hid");   /* D514: el firmware no la colocó */
    if (!fis) { klog("[I2CHID] BAR0 sin direccion (BAR0 %x, BAR1 %x, ordenes %x)\n", b0, pci_le32(&d, 0x14), pci_le32(&d, 0x04)); return false; }
    /* memoria activada (sin bus master: no hace falta DMA) */
    pci_escreve32(&d, 0x04, (pci_le32(&d, 0x04) | 0x2) & ~(1u << 10) & 0xFFFF);
    uint32_t v = janela_mapear_tipo(fis, 4096, PG_PCD | PG_PWT);
    if (!v && (fis >> 32)) {
        uint32_t novo = pci_realoc_bar_baixo(&d, 0, "i2c-hid");
        if (novo) { fis = novo; v = janela_mapear_tipo(fis, 4096, PG_PCD | PG_PWT); }
    }
    if (!v) {
        klog("[I2CHID] BAR0 %x:%08x no se pudo mapear\n", (uint32_t)(fis >> 32), (uint32_t)fis);
        return false;
    }
    mm.regs = (volatile uint8_t *)v;
    /* LPSS: tipo de función y fuera del reinicio */
    uint32_t caps = mm_ler(&mm, LPSS_PRIV_CAPS), rst = mm_ler(&mm, LPSS_PRIV_RESETS);
    klog("[I2CHID] LPSS 8086:%04x en %02x:%02x.%u, BAR0 %x:%08x; capacidades %08x (tipo %u), reinicios %08x\n", d.modelo,
         a->bus, a->disp, a->fun, (uint32_t)(fis >> 32), (uint32_t)fis, caps, (caps >> 4) & 0xF, rst);
    if (caps == 0xFFFFFFFFu) { klog("[I2CHID] el LPSS no responde (todo 1): se deja\n"); return false; }
    if (((caps >> 4) & 0xF) != 0) { klog("[I2CHID] la funcion del LPSS no es I2C (tipo %u): se deja\n", (caps >> 4) & 0xF); return false; }
    if ((rst & (LPSS_RESETS_FUNC | LPSS_RESETS_IDMA)) != (LPSS_RESETS_FUNC | LPSS_RESETS_IDMA)) {
        mm_escrever(&mm, LPSS_PRIV_RESETS, 0);
        dormir_ms(10);
        mm_escrever(&mm, LPSS_PRIV_RESETS, LPSS_RESETS_FUNC | LPSS_RESETS_IDMA);
        dormir_ms(10);
    }
    mm_escrever(&mm, LPSS_PRIV_REMAP_LO, (uint32_t)fis);
    mm_escrever(&mm, LPSS_PRIV_REMAP_HI, (uint32_t)(fis >> 32));
    uint32_t tipo = mm_ler(&mm, DW_IC_COMP_TYPE), ver = mm_ler(&mm, DW_IC_COMP_VERSION), par = mm_ler(&mm, DW_IC_COMP_PARAM_1);
    klog("[I2CHID] DesignWare: tipo %08x, version %08x, parametros %08x\n", tipo, ver, par);
    if (tipo != DW_TIPO_DESIGNWARE) {
        klog("[I2CHID] IC_COMP_TYPE no es el de un DesignWare (%08x): se deja sin tocar\n", DW_TIPO_DESIGNWARE);
        return false;
    }
    bus.ler = mm_ler; bus.escrever = mm_escrever; bus.vencido = mm_vencido; bus.ctx = &mm;
    bus.fifo_tx = ((par >> 16) & 0xFF) + 1;
    bus.fifo_rx = ((par >> 8) & 0xFF) + 1;
    if (par == 0 || par == 0xFFFFFFFFu) bus.fifo_tx = bus.fifo_rx = 8;
    /* cuentas del reloj: las del firmware (FMCN) o, sin ellas, 100 kHz con un reloj supuesto alto */
    dw_tempos_t t;
    dw_tempos_calcular(216000, &t);   /* 216 MHz: el más alto de los LPSS; con uno más lento, solo va más despacio */
    /* 400 kHz como mucho: con FMCN, sus cuentas; sin ellas, las calculadas para 216 MHz (con un reloj
     * real más lento, el bus va más despacio, nunca más rápido de lo que permite el modo rápido) */
    bool rapido = a->vel >= 400000;
    bool fmcn = a->fmcn && dw_cuentas_ok(a->fs_h, a->fs_l);
    if (rapido && fmcn) { t.fs_hcnt = a->fs_h; t.fs_lcnt = a->fs_l; t.sda_hold = a->fs_hold; }
    if (a->sscn && dw_cuentas_ok(a->ss_h, a->ss_l)) { t.ss_hcnt = a->ss_h; t.ss_lcnt = a->ss_l; if (!rapido) t.sda_hold = a->ss_hold; }
    mm.prazo = prazo_ms(50);
    if (dw_desativar(&bus)) { klog("[I2CHID] el controlador no se deja desactivar: se deja\n"); return false; }
    bus.con = DW_CON_MESTRE | DW_CON_REINICIO | DW_CON_SEM_ESCRAVO | (rapido ? DW_CON_VEL_FS : DW_CON_VEL_SS);
    mm_escrever(&mm, DW_IC_CON, bus.con);
    mm_escrever(&mm, DW_IC_SS_SCL_HCNT, t.ss_hcnt);
    mm_escrever(&mm, DW_IC_SS_SCL_LCNT, t.ss_lcnt);
    mm_escrever(&mm, DW_IC_FS_SCL_HCNT, t.fs_hcnt);
    mm_escrever(&mm, DW_IC_FS_SCL_LCNT, t.fs_lcnt);
    if (ver >= DW_VERSAO_SDA_HOLD && t.sda_hold) mm_escrever(&mm, DW_IC_SDA_HOLD, dw_sda_hold_valor(t.sda_hold));
    mm_escrever(&mm, DW_IC_INTR_MASK, 0);
    mm_escrever(&mm, DW_IC_RX_TL, 0);
    mm_escrever(&mm, DW_IC_TX_TL, bus.fifo_tx / 2);
    klog("[I2CHID] maestro a %s (cuentas %s: rapido %u/%u, normal %u/%u, SDA %u), colas %u/%u\n",
         rapido ? "400 kHz como mucho" : "100 kHz como mucho", rapido && fmcn ? "FMCN" : !rapido && a->sscn ? "SSCN" : "calculadas para 216 MHz",
         t.fs_hcnt, t.fs_lcnt, t.ss_hcnt, t.ss_lcnt, t.sda_hold, bus.fifo_tx, bus.fifo_rx);
    return true;
}

/* ------------------------------------------------------------ 3. HID over I2C */

static ihid_desc_t hd;
static hid_desc_t  campos;
static ihid_ptp_t  ptp;
static ihid_rato_t rato;
static ihid_ptp_estado_t est;
static uint8_t     desc_rel[4096];
static uint8_t     ent[1028], ent_ant[1028];
static int         ent_ant_n;
static bool        usa_ptp, usa_rato;

/* Escribe el registro (2 bytes) y lee n bytes. */
static int ler_registro(uint16_t reg, uint8_t *b, int n)
{
    uint8_t r[2] = { (uint8_t)reg, (uint8_t)(reg >> 8) };
    return xfer(r, 2, b, n);
}

static void volcar(const char *titulo, const uint8_t *b, int n)
{
    char linha[3 * 32 + 1];
    for (int i = 0; i < n; i += 32) {
        int k = 0;
        for (int j = i; j < n && j < i + 32; j++) k += snformatar(linha + k, sizeof linha - (uint32_t)k, "%02x ", b[j]);
        linha[k] = 0;
        klog("[I2CHID] %s %03x: %s\n", titulo, i, linha);
    }
}

static bool ler_descritor_hid(alvo_t *a)
{
    uint16_t regs[3] = { a->reg_desc, 0x0020, 0x0001 };
    int nr = a->dsm ? 1 : 3;   /* sin _DSM: los registros que usan Synaptics/ELAN */
    for (int i = 0; i < nr; i++) {
        if (!regs[i]) continue;
        uint8_t b[30];
        int r = ler_registro(regs[i], b, sizeof b);
        if (r) {
            klog("[I2CHID] descriptor HID en 0x%04x: transferencia %s (abort %08x, estado %08x)\n", regs[i], erro_txt(r),
                 bus.ultimo_abort, bus.ultimo_estado);
            continue;
        }
        const char *e = ihid_desc_ler(b, sizeof b, &hd);
        if (e) {
            klog("[I2CHID] descriptor HID en 0x%04x no valido (%s)\n", regs[i], e);
            volcar("desc", b, sizeof b);
            continue;
        }
        klog("[I2CHID] descriptor HID: %04x:%04x version %04x; informe %u bytes en 0x%04x; entrada 0x%04x (max %u); "
             "ordenes 0x%04x, datos 0x%04x, salida 0x%04x (max %u)\n", hd.vid, hd.pid, hd.ver, hd.tam_rel, hd.reg_rel,
             hd.reg_ent, hd.max_ent, hd.reg_cmd, hd.reg_dados, hd.reg_sai, hd.max_sai);
        return true;
    }
    return false;
}

static int ordem(const uint8_t *b, int n, const char *nome)
{
    int r = xfer(b, n, UACPI_NULL, 0);
    if (r) klog("[I2CHID] orden %s: %s (abort %08x)\n", nome, erro_txt(r), bus.ultimo_abort);
    return r;
}

/* Lee el registro de entrada: >0 = bytes del informe (en ent + 2), 0 = nada, <0 = error. */
static int ler_entrada(void)
{
    int n = hd.max_ent;
    if (n > (int)sizeof ent) n = sizeof ent;
    int r = xfer(UACPI_NULL, 0, ent, n);
    if (r) return -1;
    return ihid_entrada_tam(ent, n, &hd);
}

static bool pedir_modo_ptp(void);

static bool hid_iniciar(void)
{
    uint8_t c[16];
    ordem(c, ihid_cmd_energia(c, &hd, true), "SET_POWER(ON)");
    dormir_ms(2);
    if (ordem(c, ihid_cmd_reset(c, &hd), "RESET")) return false;
    /* tras el reinicio, el dispositivo pone un informe de tamaño 0 y levanta la interrupción: sin
     * mirar el GPIO, se espera y se lee hasta 1 s */
    dormir_ms(50);
    bool visto = false;
    for (int i = 0; i < 20 && !visto; i++) {
        int n = hd.max_ent < (int)sizeof ent ? hd.max_ent : (int)sizeof ent;
        if (xfer(UACPI_NULL, 0, ent, n) == 0 && ihid_le16(ent) == 0) visto = true;
        else dormir_ms(50);
    }
    klog("[I2CHID] RESET: %s\n", visto ? "respuesta de tamano 0 leida" : "sin la respuesta de tamano 0 (se sigue)");
    int nrel = hd.tam_rel < (int)sizeof desc_rel ? hd.tam_rel : (int)sizeof desc_rel;
    int nc = -1;
    for (int t = 0; t < 3 && nc < 0; t++) {   /* hasta 3 veces: una lectura cortada da un descriptor mal formado */
        int r = ler_registro(hd.reg_rel, desc_rel, nrel);
        if (r) { klog("[I2CHID] descriptor de informe (intento %d): %s\n", t + 1, erro_txt(r)); dormir_ms(20); continue; }
        nc = hid_analisar_tudo(desc_rel, nrel, &campos);
        if (nc < 0) { klog("[I2CHID] el descriptor de informe esta mal formado (intento %d)\n", t + 1); dormir_ms(20); }
    }
    volcar("informe", desc_rel, nrel);
    if (nc < 0) return false;
    ihid_extrair(&campos, &ptp, &rato);
    klog("[I2CHID] %d campos; panel de precision %s (informe %u, %d dedos por informe, x %d-%d, y %d-%d, %d x %d mm, "
         "modo en el Feature %u%s, selectivo %u); raton %s (informe %u, %d botones%s%s)\n", nc, ptp.ok ? "si" : "no",
         ptp.id, ptp.n_dedos, ptp.xlmin, ptp.xlmax, ptp.ylmin, ptp.ylmax, ptp.larg_mm10 / 10, ptp.alt_mm10 / 10,
         ptp.id_modo, ptp.modo.ok ? "" : " (no hay)", ptp.id_sel, rato.ok ? "si" : "no", rato.id, rato.n_botoes,
         rato.roda.ok ? ", rueda" : "", rato.pan.ok ? ", rueda horizontal" : "");
    usa_ptp = false;
    usa_rato = rato.ok;
    if (ptp.ok && ptp.modo.ok) usa_ptp = pedir_modo_ptp();
    if (!usa_ptp && !usa_rato) { klog("[I2CHID] ni panel de precision ni raton: nada que hacer\n"); return false; }
    return true;
}

/* ------------------------------------------------------------ 4 y 5. los informes */

static uint32_t informes, vazios, repetidos, ratos_em_ptp;
static uint32_t modo_reenviado_em;

/* Pide el modo de entrada 3 (y el informe selectivo). true = el dispositivo lo aceptó. */
static bool pedir_modo_ptp(void)
{
    uint8_t f[64], cmd[96];
    int nf = ihid_informe_modo(&ptp, f, sizeof f);
    int nc = nf > 0 ? ihid_cmd_set_report(cmd, sizeof cmd, &hd, IHID_TIPO_CARACT, ptp.id_modo, f, nf) : -1;
    if (nc <= 0 || ordem(cmd, nc, "SET_REPORT(modo de entrada = 3)") != 0) return false;
    nf = ihid_informe_seletivo(&ptp, f, sizeof f);
    nc = nf > 0 ? ihid_cmd_set_report(cmd, sizeof cmd, &hd, IHID_TIPO_CARACT, ptp.id_sel, f, nf) : -1;
    if (nc > 0) ordem(cmd, nc, "SET_REPORT(superficie y boton)");
    return true;
}

static void tratar(const uint8_t *r, int n)
{
    uint8_t id = 0;
    if (campos.usa_ids) { if (n < 1) return; id = r[0]; r++; n--; }
    if (usa_ptp && id == ptp.id) {
        painel_quadro_t q;
        int k = ihid_ptp_decodificar(&ptp, &est, r, n, &q);
        if (k == 1) painel_i2c_quadro(&q);
        else if (k < 0) painel_i2c_invalido();
        return;
    }
    if (usa_rato && id == rato.id) {
        /* en modo de precisión llegan informes de ratón: el panel volvió al modo ratón (se reinició
         * solo); se le vuelve a pedir el modo 3, como mucho cada 5 s, y mientras tanto mueve igual */
        if (usa_ptp && ++ratos_em_ptp >= 20 && relogio_tiques() - modo_reenviado_em > 5 * TIQUES_POR_SEGUNDO) {
            modo_reenviado_em = relogio_tiques();
            ratos_em_ptp = 0;
            klog("[I2CHID] informes de raton en modo de precision: se vuelve a pedir el modo 3 (%s)\n",
                 pedir_modo_ptp() ? "aceptado" : "rechazado");
        }
        int dx, dy, rv, rh;
        uint8_t b;
        ihid_rato_decodificar(&rato, r, n, &dx, &dy, &rv, &rh, &b);
        painel_i2c_rato(dx, dy, rv, rh, b);
        return;
    }
    /* otro informe (teclas del panel, vendedor...): se ignora */
}

static void tarefa(void *arg)
{
    (void)arg;
    for (int i = 0; i < n_alvos; i++) {
        alvo = &alvos[i];
        snformatar(estado, sizeof estado, "%s: iniciando el controlador", alvo->hid);
        if (!controlador_iniciar(alvo)) { snformatar(estado, sizeof estado, "%s: controlador no usable", alvo->hid); continue; }
        if (!ler_descritor_hid(alvo)) { snformatar(estado, sizeof estado, "%s: sin descriptor HID", alvo->hid); continue; }
        if (!hid_iniciar()) { snformatar(estado, sizeof estado, "%s: HID sin iniciar", alvo->hid); continue; }
        ihid_ptp_iniciar(&est);
        char nome[40];
        snformatar(nome, sizeof nome, "%s %04x:%04x (I2C)", alvo->hid, hd.vid, hd.pid);
        painel_modelo_t m;
        if (usa_ptp) ihid_modelo_painel(&ptp, &m);
        painel_i2c_registrar(nome, usa_ptp ? &m : UACPI_NULL);
        snformatar(estado, sizeof estado, "%s: %s", nome, usa_ptp ? "panel de precision" : "modo raton");
        klog("[I2CHID] %s en marcha por sondeo (%s)\n", nome, usa_ptp ? "panel de precision" : "modo raton");
        break;
    }
    if (!usa_ptp && !usa_rato) { klog("[I2CHID] ningun panel I2C en marcha: %s\n", estado); return; }

    uint32_t sem_nada = 0, erros_seguidos = 0, iguais_seguidos = 0;
    bool rato_repete = false;
    for (;;) {
        int k = 0;
        for (; k < 8; k++) {   /* lo que haya pendiente, hasta 8 informes por vuelta */
            int n = ler_entrada();
            if (n < 0) {
                if (++erros_seguidos == 50 || erros_seguidos % 1000 == 0)
                    klog("[I2CHID] %u lecturas seguidas fallan (ultima: abort %08x, estado %08x)\n", erros_seguidos,
                         bus.ultimo_abort, bus.ultimo_estado);
                break;
            }
            erros_seguidos = 0;
            if (n == 0) { vazios++; break; }
            /* Sin mirar el GPIO no se sabe si hay un informe nuevo: algunos dispositivos repiten el último.
             * En el panel de precisión un informe igual no cambia nada (posiciones absolutas y el tiempo
             * de barrido cambia en cada cuadro de verdad): se tira. En el modo ratón no (un movimiento
             * constante da informes iguales). */
            bool igual = n == ent_ant_n && !memcmp(ent + 2, ent_ant, (uint32_t)n);
            if (igual && !usa_ptp && !rato_repete && ++iguais_seguidos >= 50) {
                /* medio segundo de informes idénticos: el dispositivo repite el último sin tener nada
                 * nuevo (si no, el puntero se iría solo): desde ahora también se tiran en el modo ratón */
                rato_repete = true;
                klog("[I2CHID] el dispositivo repite el ultimo informe sin datos nuevos: se tiran los repetidos\n");
            }
            if (!igual) iguais_seguidos = 0;
            if (igual && (usa_ptp || rato_repete)) { repetidos++; break; }
            memcpy(ent_ant, ent + 2, (uint32_t)n);
            ent_ant_n = n;
            informes++;
            if (informes <= 3) volcar("entrada", ent, n + 2);
            tratar(ent + 2, n);
        }
        if (erros_seguidos >= 50) {
            dormir_ms(1000);   /* el bus no responde: una vez por segundo, sin cargar la CPU */
            continue;
        }
        sem_nada = k ? 0 : sem_nada + 1;
        dormir_ms(sem_nada > 100 ? 40 : 10);
    }
}
