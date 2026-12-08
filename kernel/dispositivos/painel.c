// SPDX-License-Identifier: GPL-3.0-only
/* painel.c - paneles táctiles PS/2 (touchpads) en modo absoluto, con gestos (D407).
 *
 * Hasta la v8.5.5 el panel de un portátil se usaba como un ratón PS/2: el firmware del panel hacía
 * el toque = clic (si lo hacía) y no había desplazamiento. Aquí, al arrancar (i8042.c, tras 0xF6 y
 * antes del «golpe» del IntelliMouse), se pregunta al ratón quién es:
 *   1. «golpe mágico» de Elantech (E6 E6 E6 E9 = 3C 03 C8) -> versión del firmware -> hardware v2, v3 o v4;
 *   2. «identificar» de Synaptics (orden especial 0x00 + E9: el byte del medio es 0x47) -> capacidades,
 *      capacidades extendidas, máximos y modelo; hace falta la versión 4 o más y «capacidades extendidas»;
 *   3. «informe E6» de ALPS (00 00 0A/64) -> «informe E7»: la firma de un modelo con protocolo v2.
 * Si se reconoce y se puede, se pasa al modo absoluto (paquetes de 6 bytes) y los paquetes van a
 * painel_logica.h, que los decodifica y hace los gestos; lo que sale entra en la cola del ratón por
 * mouse_painel (movimiento, botones, rueda vertical y horizontal). Si no se reconoce, una orden no
 * responde o la persona eligió «modo PS/2», el ratón queda con sus valores por defecto y todo sigue
 * como siempre (rueda IntelliMouse incluida).
 *
 * Vigilancia: si llegan más bytes que no encajan en el formato que válidos (el panel no entró de verdad
 * en el modo absoluto, por ejemplo), se deja de decodificar como panel y los bytes vuelven al ratón
 * PS/2 de 3 bytes: un panel mal reconocido nunca deja el sistema sin ratón. Ver D407. */
#include "painel.h"
#include "painel_logica.h"
#include "abi.h"
#include "console.h"
#include "cpu.h"
#include "i8042.h"
#include "mouse.h"
#include "relogio.h"
#include "sistema.h"
#include "teclado.h"
#include "texto.h"
#include "painel_reconhecer.h"
#include "processo.h"
#include "info_hardware.h"

uint32_t hid_ratos(void);   /* usb/hid.c */

static painel_modelo_t modelo;   /* lo reconocido (aunque se use como ratón PS/2) */
static int  reconhecido;         /* PAINEL_* */
static bool ativo;               /* los bytes del ratón son paquetes absolutos del panel */
static bool forcar_ps2;          /* la persona eligió el modo PS/2 */
static bool caido;               /* se volvió al PS/2 porque los paquetes no encajaban */
static bool pedir_reinicio;      /* y falta reiniciar el ratón para dejarlo en relativo (en el próximo tic) */
static bool sem_usb;             /* no usar el panel con un ratón USB enchufado */
static painel_conf_t conf;
static bool conf_pronta;
static painel_decod_t dec;
static painel_gestos_t ges;
static uint8_t  pac[6];
static int      pos;
static uint32_t tique_byte;
static uint32_t pacotes, bytes_ok, bytes_mal;   /* bytes_*: la ventana de la vigilancia */
static uint32_t alps_firma;
static char     nome[40] = "nenhum";

/* D514: un panel por I2C-HID (i2c_hid.c), con sus propios gestos y la misma configuración. */
static bool            i2c_registrado, i2c_ptp;
static painel_modelo_t modelo_i2c;
static painel_gestos_t ges_i2c;
static uint32_t        pacotes_i2c, invalidos_i2c;
static char            nome_i2c[40];

/* ------------------------------------------------------------ órdenes al panel */

/* D624: las órdenes van por painel_reconhecer.h (puro, probado en el PC con paneles simulados). */
static int  io_cmd(void *c, uint8_t b) { (void)c; return i8042_rato_cmd(b); }
static int  io_ler(void *c, uint32_t ms) { (void)c; return i8042_rato_ler_ms(ms); }
static int  io_purgar(void *c) { (void)c; return i8042_rato_purgar(); }
static uint32_t io_ms(void *c) { (void)c; return i8042_ms(); }
static void io_log(void *c, const char *l) { (void)c; klog("%s\n", l); }
static const pnl_ps2_t io = { NULL, io_cmd, io_ler, io_purgar, io_ms, io_log };
static pnl_rec_t rec;

static bool cmd(uint8_t c) { return i8042_rato_cmd(c) == 0xFA; }
static bool especial(uint8_t arg) { return pnl_respecial(&io, &rec, arg); }
static bool consulta_syn(uint8_t q, uint8_t r[3]) { return pnl_rconsulta_syn(&io, &rec, q, r); }

/* Escribir un registro de Elantech (según la versión del hardware). */
static bool elan_registro(int hw, uint8_t reg, uint8_t val)
{
    if (hw == 2)
        return cmd(0xF8) && cmd(0x11) && cmd(0xF8) && cmd(reg) && cmd(0xF8) && cmd(val) && cmd(0xE6);
    if (hw == 3)
        return cmd(0xF8) && cmd(0x00) && cmd(0xF8) && cmd(reg) && cmd(0xF8) && cmd(val) && cmd(0xE6);
    return cmd(0xF8) && cmd(0x00) && cmd(0xF8) && cmd(reg) && cmd(0xF8) && cmd(0x00) && cmd(0xF8) && cmd(val) && cmd(0xE6);
}

/* El ratón como tras 0xF6; con «forte», antes un reinicio (0xFF: deja el panel en relativo; D624: con la espera
 * larga de AA 00). */
static void restaurar(bool forte)
{
    if (forte) {
        char l[160];
        pnl_rreiniciar(&io, &rec, l, sizeof l);
        i8042_rato_purgar();
    }
    cmd(0xF6);
}

/* ------------------------------------------------------------ reconocer */

static void reconhecer(void)
{
    reconhecido = pnl_reconhecer(&io, &modelo, &rec);
    txt_copia_n(nome, rec.nome, sizeof nome);
    alps_firma = rec.alps_firma;
}

/* D624: la palanca (trackpoint) de un Synaptics por el puerto de paso: en modo absoluto sus paquetes llegan
 * dentro de los del panel (W = 3), pero solo si la palanca está «enviando». Se le manda F4 por el puerto de paso
 * (orden especial con el byte y tasa 0x28) y se tira su respuesta. Si no contesta, el panel sigue igual. */
static void ligar_palanca(void)
{
    bool ok = especial(0xF4) && cmd(0xF3) && cmd(0x28);
    int n = i8042_rato_purgar();
    klog("[PAINEL] Synaptics: palanca por el puerto de paso %s (%d bytes de respuesta)\n", ok ? "activada" : "sin respuesta", n);
}

/* Al modo absoluto. false = algo no respondió (quien llama reinicia el ratón). */
static bool ligar_absoluto(void)
{
    switch (reconhecido) {
    case PAINEL_SYNAPTICS: {
        if (!especial(SYN_MODO_SAGUI) || !cmd(0xF3) || !cmd(0x14)) return false;   /* byte de modo + tasa 20 */
        if (modelo.agm && !(especial(0x03) && cmd(0xF3) && cmd(0xC8))) {
            modelo.agm = false;
            klog("[PAINEL] Synaptics: no acepto el modo de dos dedos (AGM); sigue sin el\n");
        }
        uint8_t r[3];
        /* «leer modos» (0x01): 3B 47 y el byte de modo. Si responde y no es el pedido, no entró. */
        if (consulta_syn(0x01, r) && r[1] == modelo.firma && r[2] != SYN_MODO_SAGUI) {
            klog("[PAINEL] Synaptics: modo leido %02x en vez de %02x\n", r[2], SYN_MODO_SAGUI);
            return false;
        }
        if (modelo.passthrough) ligar_palanca();
        return true;
    }
    case PAINEL_ALPS:
        /* «golpe»: cuatro F5 y F4; luego modo remoto (F0) y otra vez flujo (EA) */
        return cmd(0xF5) && cmd(0xF5) && cmd(0xF5) && cmd(0xF5) && cmd(0xF4) && cmd(0xF0) && cmd(0xEA);
    case PAINEL_ELANTECH:
        if (modelo.versao == 2)
            return elan_registro(2, 0x10, 0x54) && elan_registro(2, 0x11, 0x88) && elan_registro(2, 0x21, 0x60);
        if (modelo.versao == 3) return elan_registro(3, 0x10, 0x0B);
        return elan_registro(4, 0x07, 0x01);
    default:
        return false;
    }
}

bool painel_detectar(bool permitir)
{
    if (!conf_pronta) { painel_conf_padrao(&conf); sem_usb = false; conf_pronta = true; }
    memset(&modelo, 0, sizeof modelo);
    reconhecido = PAINEL_NENHUM;
    ativo = false;
    caido = false;
    pos = 0;
    alps_firma = 0;
    snformatar(nome, sizeof nome, "nenhum");
    reconhecer();
    if (!reconhecido) {
        restaurar(false);
        klog("[PAINEL] sin panel tactil reconocido (%s, %d intento(s)): sigue el raton PS/2\n", nome, rec.tentativas);
        return false;
    }
    if (!permitir || forcar_ps2) {
        restaurar(false);
        klog("[PAINEL] %s: modo PS/2 de siempre (%s)\n", nome, forcar_ps2 ? "lo pidio la persona" : "sin modo absoluto");
        return false;
    }
    if (!ligar_absoluto()) {
        klog("[PAINEL] %s: el modo absoluto no respondio; vuelve a raton PS/2\n", nome);
        restaurar(true);
        return false;
    }
    painel_decod_iniciar(&dec, &modelo);
    painel_gestos_iniciar(&ges);
    pacotes = bytes_ok = bytes_mal = 0;
    ativo = true;
    klog("[PAINEL] %s en modo absoluto: toque %d, dos dedos %d, borde %d, natural %d, sensibilidad %d, al escribir %d ms, inercia %d\n",
         nome, conf.toque, conf.dois_dedos, conf.borda, conf.natural, conf.sensib, conf.ms_teclado, conf.inercia);
    if (!modelo.multidedo)   /* D624: sin cuenta de dedos no hay desplazamiento con dos dedos */
        klog("[PAINEL] %s no dice cuantos dedos hay: para desplazar, el borde (panel borde=1)\n", nome);
    return true;
}

void painel_desligar(void)
{
    if (ativo) klog("[PAINEL] %s: los bytes vuelven al raton PS/2\n", nome);
    ativo = false;
    pos = 0;
}

bool painel_ativo(void) { return ativo; }
const char *painel_nome(void) { return nome; }

/* ------------------------------------------------------------ los paquetes */

static void entregar(const painel_saida_t *s)
{
    for (int i = 0; i < s->n; i++)
        mouse_painel(s->e[i].dx, s->e[i].dy, s->e[i].rv, s->e[i].rh, s->e[i].botoes);
}

/* Vigilancia: en ventanas de 300 bytes, si se tiraron más de los que encajaron, el panel no habla el
 * formato esperado: los bytes vuelven al ratón PS/2 (paquetes de 3 bytes, sin rueda) y en el próximo tic se
 * reinicia el ratón (0xFF: relativo seguro, con su rueda), por si el panel sí estaba en absoluto pero en una
 * variante que no conocemos. */
static void vigiar(void)
{
    if (bytes_ok + bytes_mal < 300) return;
    if (bytes_mal > bytes_ok) {
        klog("[PAINEL] %s: %u bytes fuera de formato y %u validos: vuelve al raton PS/2 (D407)\n", nome, bytes_mal, bytes_ok);
        caido = true;
        ativo = false;
        pedir_reinicio = true;
        pos = 0;
        mouse_formato(0);
        /* soltar lo que tuviera pulsado un toque */
        mouse_painel(0, 0, 0, 0, 0);
    }
    bytes_ok = bytes_mal = 0;
}

void painel_byte(uint8_t b)
{
    uint32_t agora = relogio_tiques();
    if (pos > 0 && agora - tique_byte > 5) pos = 0;   /* paquete a medias de hace más de 50 ms */
    tique_byte = agora;
    if (!painel_byte_ok(&modelo, pos, b)) {
        bytes_mal += (uint32_t)pos + 1;
        pos = 0;
        if (painel_byte_ok(&modelo, 0, b)) { pac[pos++] = b; bytes_mal--; }   /* quizá empieza otro */
        vigiar();
        return;
    }
    pac[pos++] = b;
    if (pos < 6) return;
    pos = 0;
    pacotes++;
    painel_quadro_t q;
    int r = painel_decodificar(&dec, pac, &q);
    if (r < 0) bytes_mal += 6; else bytes_ok += 6;
    if (r == 1) {
        conf.desligado = sem_usb && hid_ratos() > 0;
        painel_saida_t s;
        painel_gestos_quadro(&ges, &modelo, &conf, &q, agora * 10, teclado_ultima_tecla() * 10, &s);
        entregar(&s);
    }
    vigiar();
}

void painel_tique(void)
{
    if (i2c_registrado && i2c_ptp) {
        painel_saida_t si;
        painel_gestos_tique(&ges_i2c, relogio_tiques() * 10, &si);
        entregar(&si);
    }
    if (pedir_reinicio) {
        /* Desde el tic del reloj, con las interrupciones desactivadas: tarda un momento (como al arrancar), pero
         * pasa como mucho una vez y deja un ratón que funciona. Sin modo absoluto hasta el próximo arranque o
         * hasta que la persona lo pida («panel auto»). */
        pedir_reinicio = false;
        bool ok = i8042_rato_reiniciar(false);
        caido = true;
        klog("[PAINEL] raton reiniciado en modo PS/2 tras los paquetes fuera de formato (%s)\n", ok ? "responde" : "sin respuesta");
        return;
    }
    if (!ativo) return;
    painel_saida_t s;
    painel_gestos_tique(&ges, relogio_tiques() * 10, &s);
    entregar(&s);
}

/* ------------------------------------------------------------ D624: sondeo crudo («panel sondear», root) */

static uint64_t sonda_tsc(void)
{
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

/* Una secuencia: las órdenes con lo que contesta cada una, nler bytes después (k = vino del teclado, no del
 * ratón) y lo que siga llegando en 60 ms (+xx: un byte de más delata un desfase), con el tiempo. */
static void sonda_passo(const char *nome, const uint8_t *c, int n, int nler)
{
    char l[400];
    int u = snformatar(l, sizeof l, "[SONDA] %s:", nome);
    uint64_t t0 = sonda_tsc();
    for (int i = 0; i < n && u < (int)sizeof l - 16; i++) {
        int r = i8042_rato_cmd(c[i]);
        u += snformatar(l + u, sizeof l - (size_t)u, " %02x>%s", c[i], r < 0 ? "--" : "");
        if (r >= 0) u += snformatar(l + u, sizeof l - (size_t)u, "%02x", (unsigned)r);
    }
    u += snformatar(l + u, sizeof l - (size_t)u, " |");
    for (int i = 0; i < nler && u < (int)sizeof l - 16; i++) {
        bool aux = true;
        int v = i8042_ler_cru(i == 0 && n && c[0] == 0xFF ? 2000 : 500, &aux);
        if (v < 0) u += snformatar(l + u, sizeof l - (size_t)u, " --");
        else u += snformatar(l + u, sizeof l - (size_t)u, " %02x%s", (unsigned)v, aux ? "" : "k");
    }
    for (int i = 0; i < 16 && u < (int)sizeof l - 16; i++) {
        bool aux = true;
        int v = i8042_ler_cru(60, &aux);
        if (v < 0) break;
        u += snformatar(l + u, sizeof l - (size_t)u, " +%02x%s", (unsigned)v, aux ? "" : "k");
    }
    uint32_t khz = hw_tsc_khz();
    uint32_t us = khz ? (uint32_t)((sonda_tsc() - t0) * 1000u / khz) : 0;
    snformatar(l + u, sizeof l - (size_t)u, " (%u us)", us);
    klog("%s\n", l);
}

static void sonda_especial(const char *nome, uint8_t q, bool e6)
{
    uint8_t a[4], c[10];
    int n = 0;
    syn_argumentos(q, a);
    if (e6) c[n++] = 0xE6;
    for (int i = 0; i < 4; i++) { c[n++] = 0xE8; c[n++] = a[i]; }
    c[n++] = 0xE9;
    sonda_passo(nome, c, n, 3);
}

static void sonda(void)
{
    static const uint8_t f6[] = { 0xF6 }, ff[] = { 0xFF }, f2[] = { 0xF2 }, e9[] = { 0xE9 };
    static const uint8_t e6x3[] = { 0xF6, 0xE6, 0xE6, 0xE6, 0xE9 }, e7x3[] = { 0xF6, 0xE7, 0xE7, 0xE7, 0xE9 };
    sonda_passo("estado antes de nada (E9)", e9, 1, 3);
    sonda_especial("identificar sin FF, sin E6", 0x00, false);
    sonda_passo("reinicio (FF: FA AA 00)", ff, 1, 2);
    sonda_passo("id (F2)", f2, 1, 1);
    sonda_passo("estado (E9)", e9, 1, 3);
    sonda_passo("por defecto (F6)", f6, 1, 0);
    sonda_especial("identificar sin E6 (00)", 0x00, false);
    static const uint8_t qs[] = { 0x00, 0x01, 0x02, 0x03, 0x08, 0x09, 0x0C, 0x0D, 0x0F, 0x10 };
    for (unsigned i = 0; i < sizeof qs; i++) {
        char nm[32];
        snformatar(nm, sizeof nm, "consulta %02x (E6+E8x4+E9)", qs[i]);
        sonda_especial(nm, qs[i], true);
    }
    sonda_passo("informe E6 (F6 E6x3 E9)", e6x3, 5, 3);
    sonda_passo("informe E7 (F6 E7x3 E9)", e7x3, 5, 3);
    sonda_passo("por defecto (F6)", f6, 1, 0);
    sonda_especial("identificar otra vez (E6+00)", 0x00, true);
    /* tras un segundo de calma (algunos firmwares tardan en cambiar de modo tras el reinicio) */
    uint64_t fim = sonda_tsc() + (uint64_t)hw_tsc_khz() * 1000u;
    while (hw_tsc_khz() && sonda_tsc() < fim) __asm__ volatile("pause");
    sonda_passo("por defecto (F6) tras 1 s", f6, 1, 0);
    sonda_especial("identificar tras 1 s (E6+00)", 0x00, true);
    klog("[SONDA] fin del sondeo; el raton se reinicia y se reconoce otra vez\n");
}

/* ------------------------------------------------------------ INFO_PAINEL */

int32_t painel_info(uint32_t ptr, uint32_t n)
{
    if (!conf_pronta) { painel_conf_padrao(&conf); conf_pronta = true; }
    info_painel_t i;
    memset(&i, 0, sizeof i);
    bool ints = int_salva_desliga();
    i.versao = 1;
    i.toque = conf.toque; i.dois_dedos = conf.dois_dedos; i.borda = conf.borda; i.natural = conf.natural;
    i.sensib = (unsigned char)conf.sensib; i.sem_usb = sem_usb; i.modo_ps2 = forcar_ps2;
    i.inercia = conf.inercia;
    i.ms_teclado = (unsigned)conf.ms_teclado;
    i.tipo = ativo ? (unsigned)reconhecido : PAINEL_TIPO_NENHUM;
    i.reconhecido = (unsigned)reconhecido;
    i.versao_hw = (unsigned)modelo.versao;
    i.firmware = reconhecido == PAINEL_ELANTECH ? modelo.firmware : (unsigned)(modelo.versao << 8 | modelo.menor);
    i.capacidades = reconhecido == PAINEL_ALPS ? alps_firma : modelo.capacidades;
    i.xmin = modelo.xmin; i.xmax = modelo.xmax; i.ymin = modelo.ymin; i.ymax = modelo.ymax;
    i.multidedo = modelo.multidedo;
    i.dois_dedos_pos = modelo.agm || reconhecido == PAINEL_ELANTECH;
    i.palanca = modelo.passthrough || modelo.alps_palanca;
    i.pacotes = pacotes; i.invalidos = dec.invalidos;
    i.toques = ges.toques; i.rolagens = ges.rolagens; i.palmas = ges.palmas; i.por_teclado = ges.teclado;
    i.ratos_usb = hid_ratos();
    i.desligado = caido || (ativo && sem_usb && i.ratos_usb > 0);
    txt_copia_n(i.nome, nome, sizeof i.nome);
    if (!reconhecido && i2c_registrado) {   /* D514 */
        i.tipo = i2c_ptp ? PAINEL_TIPO_I2C : PAINEL_TIPO_NENHUM;
        i.reconhecido = PAINEL_TIPO_I2C;
        i.versao_hw = 0; i.firmware = 0; i.capacidades = 0;
        i.xmin = modelo_i2c.xmin; i.xmax = modelo_i2c.xmax; i.ymin = modelo_i2c.ymin; i.ymax = modelo_i2c.ymax;
        i.multidedo = i2c_ptp; i.dois_dedos_pos = i2c_ptp; i.palanca = 0;
        i.pacotes = pacotes_i2c; i.invalidos = invalidos_i2c;
        i.toques = ges_i2c.toques; i.rolagens = ges_i2c.rolagens; i.palmas = ges_i2c.palmas; i.por_teclado = ges_i2c.teclado;
        i.desligado = sem_usb && i.ratos_usb > 0;
        txt_copia_n(i.nome, nome_i2c, sizeof i.nome);
    }
    int_restaura(ints);
    if (n > sizeof i) n = sizeof i;
    if (!usuario_ok((void *)ptr, n, true)) return ERRO_ENDERECO;
    memcpy((void *)ptr, &i, n);
    return 0;
}

int32_t painel_gravar(uint32_t ptr, uint32_t n)
{
    info_painel_t i;
    if (n < sizeof i || !usuario_ok((void *)ptr, sizeof i, false)) return ERRO_ENDERECO;
    memcpy(&i, (void *)ptr, sizeof i);
    if (i.versao == PAINEL_SONDEAR) {   /* D624: sondeo crudo, solo el administrador */
        if (processo_recursos()->uid != 0) return ERRO_ACESSO;
        klog("[SONDA] panel sondear: pedido por el administrador\n");
        bool ok = i8042_rato_sondear(sonda, !forcar_ps2);
        klog("[SONDA] raton otra vez %s (%s)\n", ok ? "en marcha" : "SIN respuesta", ativo ? "panel en modo absoluto" : "raton PS/2");
        return ok ? 0 : ERRO_NAO_EXISTE;
    }
    if (i.versao != 1) return ERRO_INVALIDO;
    bool ints = int_salva_desliga();
    if (!conf_pronta) { painel_conf_padrao(&conf); conf_pronta = true; }
    conf.toque = i.toque != 0;
    conf.dois_dedos = i.dois_dedos != 0;
    conf.borda = i.borda != 0;
    conf.natural = i.natural != 0;
    conf.inercia = i.inercia != 0;
    conf.sensib = i.sensib < 1 ? 1 : i.sensib > 10 ? 10 : i.sensib;
    conf.ms_teclado = i.ms_teclado > 2000 ? 2000 : (int)i.ms_teclado;
    sem_usb = i.sem_usb != 0;
    bool ps2 = i.modo_ps2 != 0, mudou_modo = ps2 != forcar_ps2;
    forcar_ps2 = ps2;
    int_restaura(ints);
    klog("[PAINEL] opciones: toque %d, dos dedos %d, borde %d, natural %d, sensibilidad %d, al escribir %d ms, sin USB %d, PS/2 %d, inercia %d\n",
         conf.toque, conf.dois_dedos, conf.borda, conf.natural, conf.sensib, conf.ms_teclado, sem_usb, forcar_ps2, conf.inercia);
    /* el modo: solo si hay un panel reconocido y cambia lo que se usa */
    if (mudou_modo && reconhecido && ((ps2 && ativo) || (!ps2 && !ativo))) {
        bool ok = i8042_rato_reiniciar(!ps2);
        klog("[PAINEL] modo %s -> %s (raton %s)\n", ps2 ? "PS/2" : "absoluto", ativo ? "absoluto" : "PS/2", ok ? "bien" : "sin respuesta");
    }
    return 0;
}

/* ------------------------------------------------------------ D514: paneles I2C-HID */

void painel_i2c_registrar(const char *n, const void *m)
{
    bool ints = int_salva_desliga();
    if (!conf_pronta) { painel_conf_padrao(&conf); conf_pronta = true; }
    txt_copia_n(nome_i2c, n, sizeof nome_i2c);
    memset(&modelo_i2c, 0, sizeof modelo_i2c);
    if (m) memcpy(&modelo_i2c, m, sizeof modelo_i2c);
    painel_gestos_iniciar(&ges_i2c);
    pacotes_i2c = invalidos_i2c = 0;
    i2c_ptp = m != NULL;
    i2c_registrado = true;
    int_restaura(ints);
    klog("[PAINEL] %s por I2C-HID: %s; toque %d, dos dedos %d, borde %d, natural %d, sensibilidad %d, al escribir %d ms\n",
         n, m ? "panel de precision con gestos" : "modo raton (sin gestos)", conf.toque, conf.dois_dedos, conf.borda,
         conf.natural, conf.sensib, conf.ms_teclado);
}

void painel_i2c_quadro(const void *quadro)
{
    const painel_quadro_t *q = quadro;
    bool ints = int_salva_desliga();
    if (i2c_registrado && i2c_ptp) {
        pacotes_i2c++;
        conf.desligado = sem_usb && hid_ratos() > 0;
        painel_saida_t s;
        uint32_t agora = relogio_tiques();
        painel_gestos_quadro(&ges_i2c, &modelo_i2c, &conf, q, agora * 10, teclado_ultima_tecla() * 10, &s);
        conf.desligado = false;
        entregar(&s);
    }
    int_restaura(ints);
}

void painel_i2c_rato(int dx, int dy, int rv, int rh, uint8_t botoes)
{
    bool ints = int_salva_desliga();
    pacotes_i2c++;
    if (!(sem_usb && hid_ratos() > 0)) mouse_painel(dx, dy, rv, rh, botoes);
    int_restaura(ints);
}

void painel_i2c_invalido(void)
{
    bool ints = int_salva_desliga();
    invalidos_i2c++;
    int_restaura(ints);
}
