// SPDX-License-Identifier: GPL-3.0-only
/* teclado.c - driver del teclado PS/2 (controlador i8042, IRQ 1), layouts
 * español (ES, el por defecto), ABNT2 y los de la D645 (LA, PT, US, US-Intl, UK, FR, DE, IT).
 *
 * El controlador entrega un byte por interrupción en el puerto 0x60. Con la traducción
 * activada por la BIOS (por defecto), los bytes siguen el "scan code set 1": cada tecla
 * tiene un código al ser pulsada y el mismo código + 0x80 al ser soltada; algunas
 * teclas (flechas, Ctrl y Alt de la derecha...) llegan precedidas de 0xE0.
 *
 * El trabajo del driver es transformar esa secuencia en teclas con
 * significado: seguir Shift, Ctrl, Alt, AltGr y Caps Lock, aplicar el
 * mapa del layout elegido (ES, ABNT2, LA, PT, US, US-Intl, UK, FR, DE, IT; PRD 4.4, D645) y combinar las teclas muertas (´ ` ~ ^ ¨) con la letra
 * siguiente. El resultado va a un búfer circular que lee el terminal. */
#include "teclado.h"
#include "acoes.h"
#include "console.h"
#include "cpu.h"
#include "portas.h"
#include "processo.h"
#include "sistema.h"
#include "texto.h"
#include "relogio.h"

#define PORTA_DADOS  0x60
#define PORTA_ESTADO 0x64
#define TAM_BUFFER   128

/* Mapas de teclado. Cada distribución es una lista de TECLAS QUE DIFIEREN de la base
 * (la disposición US); la tabla activa se arma al elegirla (ver armar_activo).
 * Cada tecla: código de rastreo (set 1) y 4 planos: normal, Shift, AltGr, Shift+AltGr.
 * Las teclas muertas son el propio acento sumado a MORTA; 0 = sin carácter.
 *
 * Fuente: las disposiciones físicas estándar de cada país, tal como las recogen los
 * mapas de xkeyboard-config y de la consola de Linux (kbd), datos sin copyright de
 * diseño; las tablas están escritas a mano, no copiadas de ningún fichero (D645).
 * Todo en Latin-1: el euro no existe en ese juego, así que AltGr+E (o la tecla que
 * lo da en cada país) produce 0xA4, el hueco que ISO-8859-15 dedica al euro, y la
 * fuente del sistema dibuja ahí el signo de moneda genérico. Letras de otros alfabetos
 * no se ofrecen. */
#define MORTA 0x8000
#define MA(c) (MORTA | (c))
typedef struct { uint8_t sc; uint16_t v[4]; } tec_t;
#define T(sc, ...) { sc, { __VA_ARGS__ } }
#define EURO 0xA4

/* Base US: lo que no cambia en ningún mapa (letras en esqueleto_letra). */
static const tec_t base_us[] = {
    T(0x29, '`', '~'), T(0x02, '1', '!'), T(0x03, '2', '@'), T(0x04, '3', '#'), T(0x05, '4', '$'),
    T(0x06, '5', '%'), T(0x07, '6', '^'), T(0x08, '7', '&'), T(0x09, '8', '*'), T(0x0A, '9', '('),
    T(0x0B, '0', ')'), T(0x0C, '-', '_'), T(0x0D, '=', '+'), T(0x0E, '\b', '\b'), T(0x0F, '\t', '\t'),
    T(0x1A, '[', '{'), T(0x1B, ']', '}'), T(0x1C, '\n', '\n'), T(0x27, ';', ':'), T(0x28, '\'', '"'),
    T(0x2B, '\\', '|'), T(0x33, ',', '<'), T(0x34, '.', '>'), T(0x35, '/', '?'), T(0x37, '*', '*'),
    T(0x39, ' ', ' '), T(0x4A, '-', '-'), T(0x4E, '+', '+'),
};

static const tec_t m_es[] = {
    T(0x29, 0xBA, 0xAA, '\\'), T(0x02, '1', '!', '|'), T(0x03, '2', '"', '@'), T(0x04, '3', 0xB7, '#'),
    T(0x05, '4', '$', MA('~')), T(0x06, '5', '%'), T(0x07, '6', '&', 0xAC), T(0x08, '7', '/'),
    T(0x09, '8', '('), T(0x0A, '9', ')'), T(0x0B, '0', '='), T(0x0C, '\'', '?'), T(0x0D, 0xA1, 0xBF),
    T(0x1A, MA('`'), MA('^'), '['), T(0x1B, '+', '*', ']'), T(0x27, 0xF1, 0xD1),
    T(0x28, MA(0xB4), MA(0xA8), '{'), T(0x2B, 0xE7, 0xC7, '}'),
    T(0x33, ',', ';'), T(0x34, '.', ':'), T(0x35, '-', '_'), T(0x56, '<', '>'),
};

static const tec_t m_abnt2[] = {
    T(0x29, '\'', '"'), T(0x02, '1', '!', 0xB9), T(0x03, '2', '@', 0xB2), T(0x04, '3', '#', 0xB3),
    T(0x05, '4', '$', 0xA3), T(0x06, '5', '%', 0xA2), T(0x07, '6', MA(0xA8), 0xAC), T(0x08, '7', '&'),
    T(0x09, '8', '*'), T(0x0A, '9', '('), T(0x0B, '0', ')'), T(0x0C, '-', '_'), T(0x0D, '=', '+', 0xA7),
    T(0x10, 'q', 'Q', '/'), T(0x11, 'w', 'W', '?'), T(0x12, 'e', 'E', 0xB0),
    T(0x1A, MA(0xB4), MA('`')), T(0x1B, '[', '{', 0xAA), T(0x27, 0xE7, 0xC7),
    T(0x28, MA('~'), MA('^')), T(0x2B, ']', '}', 0xBA),
    T(0x33, ',', '<'), T(0x34, '.', '>'), T(0x35, ';', ':'),
    T(0x56, '\\', '|'), T(0x73, '/', '?', 0xB0), T(0x7E, '.', '.'),
};

/* Español de Latinoamérica */
static const tec_t m_la[] = {
    T(0x29, '|', 0xB0, 0xAC), T(0x02, '1', '!', '|'), T(0x03, '2', '"', '@'), T(0x04, '3', '#', 0xB7),
    T(0x05, '4', '$', '~'), T(0x06, '5', '%', 0xBD), T(0x07, '6', '&', 0xAC), T(0x08, '7', '/', '{'),
    T(0x09, '8', '(', '['), T(0x0A, '9', ')', ']'), T(0x0B, '0', '=', '}'), T(0x0C, '\'', '?', '\\'),
    T(0x0D, 0xBF, 0xA1), T(0x10, 'q', 'Q', '@'), T(0x12, 'e', 'E', EURO),
    T(0x1A, MA(0xB4), MA(0xA8)), T(0x1B, '+', '*', MA('~')), T(0x27, 0xF1, 0xD1),
    T(0x28, '{', '[', MA('^')), T(0x2B, '}', ']', MA('`')),
    T(0x33, ',', ';'), T(0x34, '.', ':'), T(0x35, '-', '_'), T(0x56, '<', '>', '|'),
};

/* Portugués de Portugal */
static const tec_t m_pt[] = {
    T(0x29, '\\', '|'), T(0x03, '2', '"', '@'), T(0x04, '3', '#', 0xA3), T(0x05, '4', '$', 0xA7),
    T(0x06, '5', '%', EURO), T(0x07, '6', '&'), T(0x08, '7', '/', '{'), T(0x09, '8', '(', '['),
    T(0x0A, '9', ')', ']'), T(0x0B, '0', '=', '}'), T(0x0C, '\'', '?'), T(0x0D, 0xAB, 0xBB),
    T(0x12, 'e', 'E', EURO), T(0x1A, '+', '*', MA(0xA8)), T(0x1B, MA(0xB4), MA('`')),
    T(0x27, 0xE7, 0xC7), T(0x28, 0xBA, 0xAA), T(0x2B, MA('~'), MA('^')),
    T(0x33, ',', ';'), T(0x34, '.', ':'), T(0x35, '-', '_'), T(0x56, '<', '>'),
};

/* Inglés de EE. UU. internacional (teclas muertas ' ` " ~ ^ y AltGr) */
static const tec_t m_usintl[] = {
    T(0x29, MA('`'), MA('~')), T(0x02, '1', '!', 0xA1, 0xB9), T(0x03, '2', '@', 0xB2), T(0x04, '3', '#', 0xB3),
    T(0x05, '4', '$', 0xA3), T(0x06, '5', '%', EURO), T(0x07, '6', MA('^'), 0xBC), T(0x08, '7', '&', 0xBD),
    T(0x09, '8', '*', 0xBE), T(0x0C, '-', '_', 0xA5), T(0x0D, '=', '+', 0xD7, 0xF7),
    T(0x10, 'q', 'Q', 0xE4, 0xC4), T(0x11, 'w', 'W', 0xE5, 0xC5), T(0x12, 'e', 'E', 0xE9, 0xC9),
    T(0x13, 'r', 'R', 0xAE), T(0x14, 't', 'T', 0xFE, 0xDE), T(0x15, 'y', 'Y', 0xFC, 0xDC),
    T(0x16, 'u', 'U', 0xFA, 0xDA), T(0x17, 'i', 'I', 0xED, 0xCD), T(0x18, 'o', 'O', 0xF3, 0xD3),
    T(0x19, 'p', 'P', 0xF6, 0xD6), T(0x1A, '[', '{', 0xAB), T(0x1B, ']', '}', 0xBB),
    T(0x1E, 'a', 'A', 0xE1, 0xC1), T(0x1F, 's', 'S', 0xDF, 0xA7), T(0x20, 'd', 'D', 0xF0, 0xD0),
    T(0x26, 'l', 'L', 0xF8, 0xD8), T(0x27, ';', ':', 0xB6, 0xB0), T(0x28, MA(0xB4), MA(0xA8), 0xB4),
    T(0x2B, '\\', '|', 0xAC, 0xA6), T(0x2C, 'z', 'Z', 0xE6, 0xC6), T(0x2E, 'c', 'C', 0xA9, 0xA2),
    T(0x31, 'n', 'N', 0xF1, 0xD1), T(0x32, 'm', 'M', 0xB5), T(0x33, ',', '<', 0xE7, 0xC7),
    T(0x35, '/', '?', 0xBF),
};

/* Inglés del Reino Unido */
static const tec_t m_uk[] = {
    T(0x29, '`', 0xAC, 0xA6), T(0x03, '2', '"'), T(0x04, '3', 0xA3), T(0x05, '4', '$', EURO),
    T(0x12, 'e', 'E', 0xE9, 0xC9), T(0x16, 'u', 'U', 0xFA, 0xDA), T(0x17, 'i', 'I', 0xED, 0xCD),
    T(0x18, 'o', 'O', 0xF3, 0xD3), T(0x1E, 'a', 'A', 0xE1, 0xC1),
    T(0x28, '\'', '@'), T(0x2B, '#', '~'), T(0x56, '\\', '|'),
};

/* Francés (AZERTY) */
static const tec_t m_fr[] = {
    T(0x29, 0xB2), T(0x02, '&', '1'), T(0x03, 0xE9, '2', MA('~')), T(0x04, '"', '3', '#'),
    T(0x05, '\'', '4', '{'), T(0x06, '(', '5', '['), T(0x07, '-', '6', '|'), T(0x08, 0xE8, '7', MA('`')),
    T(0x09, '_', '8', '\\'), T(0x0A, 0xE7, '9', MA('^')), T(0x0B, 0xE0, '0', '@'),
    T(0x0C, ')', 0xB0, ']'), T(0x0D, '=', '+', '}'),
    T(0x10, 'a', 'A'), T(0x11, 'z', 'Z'), T(0x12, 'e', 'E', EURO),
    T(0x1A, MA('^'), MA(0xA8)), T(0x1B, '$', 0xA3, 0xA4), T(0x1E, 'q', 'Q'),
    T(0x27, 'm', 'M'), T(0x28, 0xF9, '%'), T(0x2B, '*', 0xB5), T(0x2C, 'w', 'W'),
    T(0x32, ',', '?'), T(0x33, ';', '.'), T(0x34, ':', '/'), T(0x35, '!', 0xA7), T(0x56, '<', '>'),
};

/* Alemán (QWERTZ) */
static const tec_t m_de[] = {
    T(0x29, MA('^'), 0xB0), T(0x03, '2', '"', 0xB2), T(0x04, '3', 0xA7, 0xB3), T(0x07, '6', '&'), T(0x08, '7', '/', '{'),
    T(0x09, '8', '(', '['), T(0x0A, '9', ')', ']'), T(0x0B, '0', '=', '}'), T(0x0C, 0xDF, '?', '\\'),
    T(0x0D, MA(0xB4), MA('`')), T(0x10, 'q', 'Q', '@'), T(0x12, 'e', 'E', EURO), T(0x15, 'z', 'Z'),
    T(0x1A, 0xFC, 0xDC), T(0x1B, '+', '*', MA('~')), T(0x27, 0xF6, 0xD6), T(0x28, 0xE4, 0xC4),
    T(0x2B, '#', '\''), T(0x2C, 'y', 'Y'), T(0x32, 'm', 'M', 0xB5),
    T(0x33, ',', ';'), T(0x34, '.', ':'), T(0x35, '-', '_'), T(0x56, '<', '>', '|'),
};

/* Italiano */
static const tec_t m_it[] = {
    T(0x29, '\\', '|'), T(0x03, '2', '"'), T(0x04, '3', 0xA3), T(0x05, '4', '$', EURO), T(0x07, '6', '&'),
    T(0x08, '7', '/'), T(0x09, '8', '('), T(0x0A, '9', ')'), T(0x0B, '0', '='), T(0x0C, '\'', '?', '`'),
    T(0x0D, 0xEC, '^', '~'), T(0x12, 'e', 'E', EURO),
    T(0x1A, 0xE8, 0xE9, '[', '{'), T(0x1B, '+', '*', ']', '}'), T(0x27, 0xF2, 0xE7, '@'),
    T(0x28, 0xE0, 0xB0, '#'), T(0x2B, 0xF9, 0xA7),
    T(0x33, ',', ';'), T(0x34, '.', ':'), T(0x35, '-', '_'), T(0x56, '<', '>'),
};

#define LAY_VIRGULA 1   /* el punto del teclado numérico es una coma */
#define LAY_INTL    2   /* acento + espacio da el signo simple (' " ^ ~ `) y ' + c = ç */
static const struct { const tec_t *t; uint8_t n; uint8_t flags; } lays[TECLADO_N] = {
    [TECLADO_ES]     = { m_es,     sizeof m_es / sizeof m_es[0], 0 },
    [TECLADO_ABNT2]  = { m_abnt2,  sizeof m_abnt2 / sizeof m_abnt2[0], LAY_VIRGULA },
    [TECLADO_LA]     = { m_la,     sizeof m_la / sizeof m_la[0], 0 },
    [TECLADO_PT]     = { m_pt,     sizeof m_pt / sizeof m_pt[0], LAY_VIRGULA },
    [TECLADO_US]     = { 0, 0, 0 },
    [TECLADO_USINTL] = { m_usintl, sizeof m_usintl / sizeof m_usintl[0], LAY_INTL },
    [TECLADO_UK]     = { m_uk,     sizeof m_uk / sizeof m_uk[0], 0 },
    [TECLADO_FR]     = { m_fr,     sizeof m_fr / sizeof m_fr[0], 0 },
    [TECLADO_DE]     = { m_de,     sizeof m_de / sizeof m_de[0], LAY_VIRGULA },
    [TECLADO_IT]     = { m_it,     sizeof m_it / sizeof m_it[0], LAY_VIRGULA },
};

/* Letras de la base US por código de rastreo. */
static uint16_t esqueleto_letra(uint8_t sc, int plano)
{
    static const char f1[] = "qwertyuiop", f2[] = "asdfghjkl", f3[] = "zxcvbnm";
    char c = 0;
    if (sc >= 0x10 && sc <= 0x19) c = f1[sc - 0x10];
    else if (sc >= 0x1E && sc <= 0x26) c = f2[sc - 0x1E];
    else if (sc >= 0x2C && sc <= 0x32) c = f3[sc - 0x2C];
    if (!c) return 0;
    return plano == 0 ? (uint16_t)c : plano == 1 ? (uint16_t)(c - 32) : 0;
}

/* Valor de una tecla en un plano (0 normal, 1 Shift, 2 AltGr, 3 Shift+AltGr). */
static uint16_t valor_de(int lay, uint8_t sc, int plano)
{
    if (lay < 0 || lay >= TECLADO_N || sc >= 0x80 || plano < 0 || plano > 3) return 0;
    for (int i = 0; i < lays[lay].n; i++)
        if (lays[lay].t[i].sc == sc) return lays[lay].t[i].v[plano];
    for (unsigned i = 0; i < sizeof base_us / sizeof base_us[0]; i++)
        if (base_us[i].sc == sc) return base_us[i].v[plano];
    return esqueleto_letra(sc, plano);
}

static int layout = TECLADO_ES;
/* Tabla activa, armada al elegir la distribución: [código de rastreo][plano]. */
static uint16_t ativo[0x80][4];

static void armar_activo(int lay)
{
    for (int sc = 0; sc < 0x80; sc++)
        for (int p = 0; p < 4; p++) ativo[sc][p] = valor_de(lay, (uint8_t)sc, p);
}

/* ¿Es una letra para Bloq Mayús? a-z, o una acentuada de Latin-1 cuya tecla da también un
 * carácter no ASCII con Shift (ñ/Ñ, ü/Ü, è/é...); la fila de dígitos del francés no cuenta. */
static bool tecla_letra(uint8_t sc)
{
    uint16_t b = ativo[sc][0], s = ativo[sc][1];
    if (b >= 'a' && b <= 'z') return true;
    return b >= 0xE0 && b <= 0xFE && b != 0xF7 && s >= 0x80 && !(s & MORTA);
}

/* Teclado numérico con Num Lock desactivado y teclas extendidas (0xE0). */
static int navegacao(uint8_t sc)
{
    switch (sc) {
    case 0x48: return TECLA_CIMA;     case 0x50: return TECLA_BAIXO;
    case 0x4B: return TECLA_ESQUERDA; case 0x4D: return TECLA_DIREITA;
    case 0x47: return TECLA_HOME;     case 0x4F: return TECLA_END;
    case 0x49: return TECLA_PGUP;     case 0x51: return TECLA_PGDN;
    case 0x52: return TECLA_INSERT;   case 0x53: return TECLA_DELETE;
    default: return 0;
    }
}

/* Combinación de tecla muerta + letra. Cada línea: acento, letras base y
 * resultados en el mismo orden (Latin-1). */
static const struct { uint8_t acento; const char *base; const char *resultado; } combinacoes[] = {
    { 0xB4, "aeiouyAEIOUY", "\xE1\xE9\xED\xF3\xFA\xFD\xC1\xC9\xCD\xD3\xDA\xDD" },
    { '`',  "aeiouAEIOU",   "\xE0\xE8\xEC\xF2\xF9\xC0\xC8\xCC\xD2\xD9" },
    { '^',  "aeiouAEIOU",   "\xE2\xEA\xEE\xF4\xFB\xC2\xCA\xCE\xD4\xDB" },
    { '~',  "aonAON",       "\xE3\xF5\xF1\xC3\xD5\xD1" },
    { 0xA8, "aeiouyAEIOU",  "\xE4\xEB\xEF\xF6\xFC\xFF\xC4\xCB\xCF\xD6\xDC" },
};

/* Signo simple que se escribe con «acento + espacio» o con un acento sin pareja. En el
 * español y los demás es el propio acento; en US-Intl, el signo ASCII de la tecla. */
static uint8_t acento_visivel(uint8_t a)
{
    if (!(lays[layout].flags & LAY_INTL)) return a;
    return a == 0xB4 ? '\'' : a == 0xA8 ? '"' : a;
}

static uint16_t buffer[TAM_BUFFER];
static uint8_t mods_buffer[TAM_BUFFER];   /* modificadores al pulsar cada tecla (D119) */
static volatile uint32_t ini, fim;
static uint32_t mods;
static bool estendida, num_lock;
static uint8_t morta;   /* acento esperando la próxima letra (0 = ninguno) */
/* D251: modificadores del escritorio remoto (inyectados), aparte de los del
 * teclado real para que uno no pise al otro; lo que se ve es la unión. */
static uint32_t mods_iny;

/* Atajo para alternar entre dos distribuciones (Alt+Mayús, como en Windows): se decide al
 * soltar, y solo si no se pulsó otra tecla entre medias. */
static int atalho_a = -1, atalho_b = -1;
static bool atalho_pend;
static uint32_t trocas;   /* cuántas veces se ha cambiado con el atajo (la bandeja mira si cambió) */

static void atalho_soltou(void)
{
    if (!atalho_pend) return;
    atalho_pend = false;
    klog("[TECLADO] atajo Alt+Mayús: %d <-> %d (ahora %d)\n", atalho_a, atalho_b, layout);
    if (atalho_a < 0 || atalho_b < 0) return;
    teclado_layout(layout == atalho_a ? atalho_b : atalho_a);
    trocas++;
}

static void guardar(int tecla)
{
    uint32_t prox = (fim + 1) % TAM_BUFFER;
    if (prox == ini)
        return;   /* búfer lleno: la tecla se pierde en vez de sobrescribir las antiguas */
    buffer[fim] = (uint16_t)tecla;
    mods_buffer[fim] = (uint8_t)(mods | mods_iny);
    fim = prox;
    acordar(teclado_canal());   /* quien estaba esperando una tecla vuelve a quedar listo */
}

/* Canal en el que los procesos esperan por teclas (ver bloquear/acordar). */
static const char canal = 0;
const void *teclado_canal(void) { return &canal; }

static void atualizar_leds(void)
{
    /* Comando 0xED + máscara (bit 2 = Caps Lock, bit 1 = Num Lock). La
     * respuesta (0xFA) llega por la IRQ y se ignora allí. */
    for (int i = 0; i < 10000 && (porta_le8(PORTA_ESTADO) & 2); i++) ;
    porta_escreve8(PORTA_DADOS, 0xED);
    for (int i = 0; i < 10000 && (porta_le8(PORTA_ESTADO) & 2); i++) ;
    porta_escreve8(PORTA_DADOS, (uint8_t)(((mods & MOD_CAPS) ? 4 : 0) | (num_lock ? 2 : 0)));
}

static void caractere(int c)
{
    if (morta) {
        uint8_t acento = morta;
        morta = 0;
        if (c == ' ') { guardar(acento_visivel(acento)); return; }   /* acento + espacio = el propio acento */
        if (acento == 0xB4 && (c == 'c' || c == 'C') && (lays[layout].flags & LAY_INTL)) {
            guardar(c == 'c' ? 0xE7 : 0xC7);   /* US-Intl: ' + c = ç */
            return;
        }
        for (unsigned i = 0; i < sizeof combinacoes / sizeof combinacoes[0]; i++) {
            if (combinacoes[i].acento != acento) continue;
            for (int k = 0; combinacoes[i].base[k]; k++)
                if ((uint8_t)combinacoes[i].base[k] == c) {
                    guardar((uint8_t)combinacoes[i].resultado[k]);
                    return;
                }
        }
        guardar(acento_visivel(acento));   /* combinación inválida: el acento y después la letra */
    }
    guardar(c);
}

/* Teclas sostenidas ahora (B4): un bit por código de rastreo, 0-127 para
 * las comunes y 128-255 para las extendidas (E0 xx). Los juegos necesitan saber
 * que la flecha sigue pulsada, y no solo que fue pulsada una vez; el
 * camino normal de caracteres no dice cuándo se suelta la tecla. */
static volatile uint8_t seguradas[32];
static uint8_t seguradas_iny[32];   /* D251: las sostenidas desde el escritorio remoto */

void teclado_seguradas(uint8_t mapa[32])
{
    bool i = int_salva_desliga();
    for (int k = 0; k < 32; k++) mapa[k] = (uint8_t)(seguradas[k] | seguradas_iny[k]);
    int_restaura(i);
}

static volatile uint32_t tique_tecla;   /* D407: tic de la última tecla pulsada (sin los modificadores solos) */

uint32_t teclado_ultima_tecla(void) { return tique_tecla; }

void teclado_byte(uint8_t b)
{
    if (b == 0xFA || b == 0xFE || b == 0x00 || b == 0xFF)
        return;   /* respuestas del teclado (ACK, reenviar, error) */
    if (b == 0xE0) { estendida = true; return; }
    if (b == 0xE1) return;   /* Pause: secuencia larga sin uso aquí */

    bool solta = b & 0x80;
    uint8_t sc = b & 0x7F;
    bool ext = estendida;
    estendida = false;
    if (!(ext && sc == 0x2A)) {   /* o "shift falso" de las flechas no cuenta */
        uint8_t k = (uint8_t)(sc | (ext ? 0x80 : 0));
        if (solta) seguradas[k >> 3] &= (uint8_t)~(1u << (k & 7));
        else seguradas[k >> 3] |= (uint8_t)(1u << (k & 7));
    }

    /* Modificadores. */
    uint32_t m = 0;
    if (sc == 0x2A || sc == 0x36) m = MOD_SHIFT;
    else if (sc == 0x1D) m = MOD_CTRL;
    else if (sc == 0x38) m = ext ? MOD_ALTGR : MOD_ALT;
    else if (ext && (sc == 0x5B || sc == 0x5C)) m = MOD_SUPER;   /* tecla Windows (D065, D119) */
    if (m) {
        if (ext && sc == 0x2A) return;   /* "shift falso" que algunos teclados envían junto a las flechas */
        if (solta) mods &= ~m; else mods |= m;
        if (m == MOD_SHIFT || m == MOD_ALT) {   /* atajo Alt+Mayús: armado al tener las dos, decidido al soltar */
            if (solta) atalho_soltou();
            else if ((mods & MOD_SHIFT) && (mods & MOD_ALT)) atalho_pend = true;
        }
        /* La tecla Windows también entra en el buffer al pulsarla: el gestor de
         * ventanas decide al soltarla si era sola (menú) o Windows+otra (D119). */
        if (m == MOD_SUPER && !solta) guardar(TECLA_SUPER);
        return;
    }
    if (solta)
        return;
    atalho_pend = false;   /* otra tecla de por medio: no era el atajo */
    tique_tecla = relogio_tiques();   /* D407: el panel táctil no hace caso un momento tras escribir */

    /* D403: teclas multimedia (silencio E0 20, bajar E0 2E y subir E0 30 el volumen), las del
     * teclado y las del panel táctil de los HP (QuickTouch, D405): no van al búfer, son acciones
     * del sistema (con su aviso en pantalla); aquí solo se encolan (acoes.c). */
    if (ext && (sc == 0x20 || sc == 0x2E || sc == 0x30)) {
        acao_sistema(sc == 0x20 ? ACAO_SILENCIO : sc == 0x2E ? ACAO_VOLUME_MENOS : ACAO_VOLUME_MAIS,
                     ORIGEM_ACAO_TECLADO);
        return;
    }

    /* Impr Pant: E0 37 (Alt+Impr Pant sale como SysRq, 0x54 sin E0). D125 */
    if ((ext && sc == 0x37) || (!ext && sc == 0x54)) { guardar(TECLA_IMPRPANT); return; }
    if (sc == 0x3A) { mods ^= MOD_CAPS; atualizar_leds(); return; }
    if (sc == 0x45) { num_lock = !num_lock; atualizar_leds(); return; }
    if (sc == 0x01) { morta = 0; guardar(TECLA_ESC); return; }
    if (sc >= 0x3B && sc <= 0x44) { guardar(TECLA_F1 + (sc - 0x3B)); return; }
    if (sc == 0x57 || sc == 0x58) { guardar(TECLA_F11 + (sc - 0x57)); return; }

    if (ext) {
        if (sc == 0x1C) { caractere('\n'); return; }   /* Enter del teclado numérico */
        if (sc == 0x35) { caractere('/'); return; }    /* / del teclado numérico */
        int n = navegacao(sc);
        if (n) guardar(n);
        return;
    }
    if (sc >= 0x47 && sc <= 0x53 && sc != 0x4A && sc != 0x4E) {
        if (!num_lock) { int n = navegacao(sc); if (n) guardar(n); return; }
        static const char numerico[] = "789-456+1230,";   /* coma: el "Del" del ABNT2 */
        caractere(sc == 0x53 && !(lays[layout].flags & LAY_VIRGULA) ? '.' : numerico[sc - 0x47]);
        return;
    }

    uint16_t v;
    uint8_t base = (uint8_t)ativo[sc][0];
    bool shift = mods & MOD_SHIFT;
    if (mods & MOD_ALTGR) {
        v = ativo[sc][shift ? 3 : 2];
        if (!v && shift) v = ativo[sc][2];
        if (!v) return;
    } else {
        v = ativo[sc][shift ? 1 : 0];
        if (!v)
            return;
        /* Bloq Mayús invierte solo las letras (y la ç, la ñ, la ü...). */
        if ((mods & MOD_CAPS) && tecla_letra(sc))
            v = shift ? (uint16_t)base : (uint16_t)(base >= 'a' && base <= 'z' ? base - 32 : base - 0x20);
    }
    if (v & MORTA) {
        if (morta) { uint8_t a = morta; morta = 0; guardar(a); }   /* dos muertas seguidas */
        morta = (uint8_t)(v & 0xFF);
        return;
    }
    if ((mods & MOD_CTRL) && !(mods & MOD_ALTGR) && base >= 'a' && base <= 'z') {
        morta = 0;
        guardar(base & 0x1F);   /* Ctrl+letra: código de control */
        return;
    }
    caractere(v);
}

void teclado_iniciar(void)
{
    /* La lectura del controlador (puertos 0x60/0x64) la hace i8042.c, que
     * entrega cada byte del teclado a teclado_byte(). Ver D020. */
    ini = fim = 0;
    armar_activo(layout);
    mods = 0;
    num_lock = false;
    atualizar_leds();
}

int teclado_tentar_mods(uint32_t *m)
{
    bool i = int_salva_desliga();
    int t = -1;
    if (ini != fim) {
        t = buffer[ini];
        if (m) *m = mods_buffer[ini];
        ini = (ini + 1) % TAM_BUFFER;
    }
    int_restaura(i);
    return t;
}

int teclado_tentar(void) { return teclado_tentar_mods(NULL); }

/* D317: ¿hay en el búfer, sin sacarla, la tecla "t"? */
bool teclado_contem(int t)
{
    bool i = int_salva_desliga(), achou = false;
    for (uint32_t k = ini; k != fim; k = (k + 1) % TAM_BUFFER)
        if (buffer[k] == t) { achou = true; break; }
    int_restaura(i);
    return achou;
}

int teclado_pendentes(void)
{
    bool i = int_salva_desliga();
    int n = (fim - ini + TAM_BUFFER) % TAM_BUFFER;
    int_restaura(i);
    return n;
}

int teclado_ler(void)
{
    for (;;) {
        int t = teclado_tentar();
        if (t >= 0) return t;
        cpu_espera();   /* duerme hasta la próxima interrupción (tecla o reloj) */
    }
}

uint32_t teclado_modificadores(void) { return mods | mods_iny; }

uint8_t teclado_leds_usb(void) { return (uint8_t)((num_lock ? 1 : 0) | ((mods & MOD_CAPS) ? 2 : 0)); }

int teclado_layout(int novo)
{
    if (novo >= 0 && novo < TECLADO_N) {
        bool i = int_salva_desliga();
        layout = novo;
        armar_activo(novo);
        morta = 0;   /* un acento pendiente del layout antiguo no vale en el nuevo */
        int_restaura(i);
    }
    return layout;
}

/* Valor de una tecla de una distribución en un plano (para la vista previa de Configuración). */
int teclado_valor(int lay, int sc, int plano) { return valor_de(lay, (uint8_t)sc, plano); }

/* Repetición de teclas (D645): retardo 0-3 = 250/500/750/1000 ms; velocidad 0-31 = 30 a 2 por s
 * (formato del comando 0xF3 del i8042). El teclado USB no repite solo: hid.c lo hace con estos valores. */
static uint8_t rep_atraso = 1, rep_taxa = 0;   /* 500 ms y 30 por segundo (lo que hacía hid.c antes de ser configurable) */

static void aplicar_repeticao_ps2(void)
{
    for (int i = 0; i < 10000 && (porta_le8(PORTA_ESTADO) & 2); i++) ;
    porta_escreve8(PORTA_DADOS, 0xF3);
    for (int i = 0; i < 10000 && (porta_le8(PORTA_ESTADO) & 2); i++) ;
    porta_escreve8(PORTA_DADOS, (uint8_t)((rep_atraso << 5) | rep_taxa));
}

static int fijar_repeticao(int atraso, int taxa)
{
    if (atraso < 0 || atraso > 3 || taxa < 0 || taxa > 31) return ERRO_INVALIDO;
    rep_atraso = (uint8_t)atraso; rep_taxa = (uint8_t)taxa;
    aplicar_repeticao_ps2();
    return 0;
}

/* Para hid.c: retardo y período en tics (10 ms). */
uint32_t teclado_repeticao_atraso(void) { return (uint32_t)(rep_atraso + 1) * 25; }
uint32_t teclado_repeticao_cada(void)
{
    /* periodo = (8 + A) * 2^B * 4,17 ms, con A = bits 0-2 y B = bits 3-4 */
    uint32_t ms = (uint32_t)((8 + (rep_taxa & 7)) * (1 << ((rep_taxa >> 3) & 3))) * 417 / 100;
    uint32_t t = (ms + 5) / 10;
    return t ? t : 1;
}

/* SIS_TECLADO (layout o -1): cambia el layout y devuelve el actual.
 * novo = -2: valor de una tecla (b = layout, c = código de rastreo, d = plano 0-3);
 * -3: repetición (b = retardo, c = velocidad); -4: leer la repetición ((retardo << 8) | velocidad);
 * -5: atajo (b, c = las dos distribuciones, -1 = sin atajo); -6: leer el atajo ((a + 1) << 8 | (b + 1));
 * -7: cuántas veces se ha cambiado de distribución con el atajo. */
int32_t sis_teclado(uint32_t novo, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)e;
    int32_t n = (int32_t)novo;
    if (n == -1) return layout;
    if (n >= 0) return n < TECLADO_N ? teclado_layout(n) : ERRO_INVALIDO;
    if (n == -2) return (int32_t)valor_de((int)b, (uint8_t)c, (int)d);
    if (n == -3) return fijar_repeticao((int)b, (int)c);
    if (n == -4) return (rep_atraso << 8) | rep_taxa;
    if (n == -5) {
        int32_t x = (int32_t)b, y = (int32_t)c;
        if (x == -1 || y == -1 || x == y) { atalho_a = atalho_b = -1; return 0; }
        if (x < 0 || x >= TECLADO_N || y < 0 || y >= TECLADO_N) return ERRO_INVALIDO;
        atalho_a = x; atalho_b = y;
        return 0;
    }
    if (n == -6) return ((atalho_a + 1) << 8) | (atalho_b + 1);
    if (n == -7) return (int32_t)trocas;
    return ERRO_INVALIDO;
}

/* ------------------------------------------------ entrada inyectada (D251)
 *
 * El escritorio remoto (vncd, mejora 097) no manda códigos de rastreo sino
 * teclas ya traducidas (Latin-1 o TECLA_*) y el estado de sus modificadores.
 * Se meten en el mismo búfer que las del teclado real, con los modificadores
 * de ese momento, así que el gestor de ventanas no las distingue: Alt+Tab,
 * Alt+F4, la tecla Windows y Ctrl+Alt+Supr funcionan igual. Lo único que se
 * guarda aparte es el estado (modificadores y teclas sostenidas), para
 * soltarlo todo si el servidor se va con algo pulsado. */

/* El código de rastreo que daría la tecla en el layout actual, para el mapa de
 * teclas sostenidas (lo usan los juegos); -1 si no hay (letras acentuadas...). */
static int rastreo_de(int t)
{
    switch (t) {
    case TECLA_CIMA: return 0x80 | 0x48;     case TECLA_BAIXO: return 0x80 | 0x50;
    case TECLA_ESQUERDA: return 0x80 | 0x4B; case TECLA_DIREITA: return 0x80 | 0x4D;
    case TECLA_HOME: return 0x80 | 0x47;     case TECLA_END: return 0x80 | 0x4F;
    case TECLA_PGUP: return 0x80 | 0x49;     case TECLA_PGDN: return 0x80 | 0x51;
    case TECLA_INSERT: return 0x80 | 0x52;   case TECLA_DELETE: return 0x80 | 0x53;
    case TECLA_ESC: return 0x01;             case TECLA_SUPER: return 0x80 | 0x5B;
    case TECLA_IMPRPANT: return 0x80 | 0x37;
    case TECLA_F11: return 0x57;             case TECLA_F12: return 0x58;
    case '\n': return 0x1C;  case '\b': return 0x0E;  case '\t': return 0x0F;  case ' ': return 0x39;
    default: break;
    }
    if (t >= TECLA_F1 && t <= TECLA_F10) return 0x3B + (t - TECLA_F1);
    if (t >= 1 && t <= 26) t = 'a' + t - 1;   /* Ctrl+letra: la letra */
    if (t <= 0 || t > 0xFF) return -1;
    for (int sc = 1; sc < 0x80; sc++)
        if (ativo[sc][0] == t || ativo[sc][1] == t) return sc;
    return -1;
}

static void marcar_iny(int k, bool lig)
{
    if (k < 0 || k > 0xFF) return;
    if (lig) seguradas_iny[k >> 3] |= (uint8_t)(1u << (k & 7));
    else seguradas_iny[k >> 3] &= (uint8_t)~(1u << (k & 7));
}

/* tecla: 0 (solo cambian los modificadores) o un código válido (lo comprueba
 * quien llama); m: MOD_SHIFT | MOD_CTRL | MOD_ALT pulsados ahora en el remoto. */
void teclado_injetar(int tecla, uint32_t m, bool pulsada)
{
    bool i = int_salva_desliga();
    mods_iny = (mods_iny & MOD_SUPER) | (m & (MOD_SHIFT | MOD_CTRL | MOD_ALT));
    if (tecla == TECLA_SUPER) {
        if (pulsada) mods_iny |= MOD_SUPER; else mods_iny &= ~(uint32_t)MOD_SUPER;
    }
    marcar_iny(0x2A, mods_iny & MOD_SHIFT);
    marcar_iny(0x1D, mods_iny & MOD_CTRL);
    marcar_iny(0x38, mods_iny & MOD_ALT);
    marcar_iny(0x80 | 0x5B, mods_iny & MOD_SUPER);
    if (tecla) {
        marcar_iny(rastreo_de(tecla), pulsada);
        if (pulsada) {
            int t = tecla;
            /* Ctrl+letra da el código de control, como el teclado real. */
            if ((mods_iny & MOD_CTRL) && ((t >= 'a' && t <= 'z') || (t >= 'A' && t <= 'Z'))) t &= 0x1F;
            guardar(t);
        }
    }
    int_restaura(i);
}

/* El servidor se fue (o soltó el permiso): nada remoto queda pulsado. */
void teclado_injetar_soltar(void)
{
    bool i = int_salva_desliga();
    mods_iny = 0;
    memset(seguradas_iny, 0, sizeof seguradas_iny);
    int_restaura(i);
}
