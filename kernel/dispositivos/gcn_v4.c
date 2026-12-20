// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_v4.c - gpu3d v4 en las Radeon GCN de gfx8 (Carrizo; D642): lógica pura. El comprobador de los programas que
 * traduce la libsgl (formato de gcn_v4.h) y el estado de un dibujo v4 en paquetes PM4. El driver (gpu3d_gcn_v4.inc) pone
 * la memoria y las entregas; tests/gcn_v4_unidad.c y tests/sgl/gcn_sim.c lo prueban en el PC.
 *
 * El comprobador es la frontera: lo que llega es de un programa de usuario y acaba ejecutándose en la GPU con VMID 0
 * (toda la memoria que la GPU ve). Por eso solo pasan las instrucciones que emite sgl_gcn.c y, sobre todo:
 *   - ninguna que escriba en la memoria (ni MUBUF/MTBUF/MIMG de escritura, ni DS, ni SMEM de escritura);
 *   - las lecturas (buffer_load_format_xyzw, image_sample*) solo con los descriptores que pone el driver: los SGPR de
 *     usuario (que el programa no puede escribir) o los que el propio programa carga de la tabla del driver con
 *     s_load_dwordx8/x4 (en SGPR que ninguna otra instrucción puede escribir);
 *   - los SGPR que el programa puede escribir son solo los de sus máscaras y contadores;
 *   - saltos solo al principio de una instrucción del programa, que acaba en s_endpgm;
 *   - con tabla, las cargas de los descriptores y su s_waitcnt lgkmcnt(0) van antes de cualquier salto y antes del
 *     primer muestreo, que solo usa descriptores ya cargados: si no, los SGPR 52 en adelante tendrían lo que dejó otra
 *     onda (o una carga a medias) y el muestreo leería de cualquier dirección (revisión de la D642);
 *   - D685, con la tabla de atributos (G4V4_F_ATAB): los V# de los atributos (s24-s87) se cargan de la tabla del driver al
 *     principio, se esperan (lgkmcnt 0), se leen los atributos y se espera (vmcnt 0), todo antes de la primera instrucción
 *     escalar que pueda escribir un SGPR, de cualquier salto y de las cargas de la tabla de texturas («el prólogo»); y
 *     ningún salto puede caer dentro del prólogo: esos SGPR son después del control de flujo, que el programa sí escribe.
 * Un bucle sin fin no se puede descartar aquí: lo corta la valla del driver (anillo parado y 3D apagado, D244).
 * Números: el manual «AMD GCN3 ISA» y aco_opcodes.py de Mesa 23.1.9 (MIT; la columna de gfx8). Código propio. */
#include "gcn_v4d.h"
#include "gcn_tri.h"

static void motivo(char *m, int nm, const char *t, unsigned i)
{
    int k = 0;
    if (!m || nm < 2) return;
    for (; t[k] && k < nm - 1; k++) m[k] = t[k];
    const char *s = " (palabra ";
    for (int j = 0; s[j] && k < nm - 1; j++) m[k++] = s[j];
    char d[12]; int n = 0;
    do { d[n++] = (char)('0' + i % 10u); i /= 10u; } while (i && n < 11);
    while (n && k < nm - 1) m[k++] = d[--n];
    if (k < nm - 1) m[k++] = ')';
    m[k] = 0;
}

typedef struct {
    const g4v4_cab_t *c;
    int fs, tab, atab;
    unsigned cf_lim;             /* los SGPR del control de flujo: de G4V4_S_VIVO a cf_lim - 1 */
    /* D685: el prólogo de los atributos (con atab): 0 cargando los V#, 1 listos (se pueden leer los atributos), 2 cerrado */
    unsigned at_fase, at_carr, at_pend, at_fim;
} ctx_t;

/* D685: se cierra el prólogo de los atributos (lo que viene puede escribir SGPR o saltar). 0 si quedan atributos sin
 * esperar (una carga en vuelo con un V# que se va a pisar) o sin cargar alguno. */
static int at_fechar(ctx_t *x, unsigned i)
{
    if (!x->atab || x->at_fase == 2u) return 1;
    if (x->at_fase != 1u || x->at_pend) return 0;
    x->at_fase = 2u;
    x->at_fim = i;
    return 1;
}

/* Un operando de 9 bits de una instrucción vectorial: un VGPR declarado o una constante (el literal, si se admite). */
static int op9(const ctx_t *x, unsigned s, int literal)
{
    if (s >= 256u) return s - 256u < x->c->nvgpr;
    if (s >= 128u && s <= 208u) return 1;
    if (s >= 240u && s <= 247u) return 1;
    return literal && s == 255u;
}
static int vg(const ctx_t *x, unsigned r, unsigned n) { return r + n <= x->c->nvgpr; }
/* Un SGPR (par, de 64 bits) de las máscaras del programa. */
static int s_masc(const ctx_t *x, unsigned r) { return r >= G4V4_S_VIVO && !(r & 1u) && r + 1u < x->cf_lim; }
static int s_masc_ou_exec(const ctx_t *x, unsigned r) { return r == 126u || s_masc(x, r); }
static int s_cont(const ctx_t *x, unsigned r) { return r >= G4V4_S_CF && r < x->cf_lim; }

static int vop1_ok(unsigned op)
{
    return op == 0x01u || op == 0x08u || op == 0x1Bu || op == 0x1Cu || op == 0x1Fu || op == 0x20u || op == 0x21u || op == 0x22u ||
           op == 0x24u || op == 0x29u || op == 0x2Au;
}
static int vop2_ok(unsigned op) { return op == 0x01u || op == 0x02u || op == 0x05u || op == 0x0Au || op == 0x0Bu; }
static int cmp_ok(unsigned op) { return op == 0x41u || op == 0x42u || op == 0x43u || op == 0x44u || op == 0x46u || op == 0x4Du; }

/* La palabra de control de DPP: el registro, quad_perm, sin modificadores y con todas las filas y bancos. */
static int dpp_ok(const ctx_t *x, uint32_t w1) { return (w1 & 0xFFu) < x->c->nvgpr && !((w1 >> 16) & 0xFFu) && (w1 >> 24) == 0xFFu; }

#define NAO(t) do { motivo(m, nm, (t), i); return 0; } while (0)

int g4v4_validar(const void *blob, unsigned bytes, int tipo, char *m, int nm)
{
    static uint8_t ini[(G4V4_MAX_DW + 7u) / 8u];
    static uint16_t salto_de[256], salto_a[256];
    unsigned nsaltos = 0, i = 0, carregado = 0, pronta = 0;
    const g4v4_cab_t *c = (const g4v4_cab_t *)blob;
    if (!blob || bytes < sizeof *c + 8u || (bytes & 3u)) NAO("programa demasiado corto");
    if (c->magia != G4V4_MAGIA || c->versao != G4V4_VERSAO) NAO("no es un programa de GCN de esta version");
    if (c->tipo != (unsigned)(tipo ? 1 : 0)) NAO("etapa equivocada");
    if (!c->ndw || c->ndw > G4V4_MAX_DW || bytes != sizeof *c + 4u * c->ndw + 4u) NAO("tamano que no cuadra");
    if (c->nvgpr < 2u || c->nvgpr > G4V4_MAX_VGPR || c->nuni > G4V4_MAX_UNI || c->natrib > G4V4_MAX_ATRIB || c->nparam > G4V4_MAX_VARY ||
        c->namost > G4V4_MAX_AMOST || c->cubo) NAO("cabecera fuera de rango");
    ctx_t X = { c, tipo != 0, (c->flags & G4V4_F_TAB) != 0, (c->flags & G4V4_F_ATAB) != 0, 0, 0, 0, 0, 0 }, *x = &X;
    if (x->fs) {
        if ((c->flags & ~(G4V4_F_KILL | G4V4_F_POS | G4V4_F_FACE | G4V4_F_TAB)) || c->natrib) NAO("banderas de fragmentos que no valen");
        if (c->nparam < 32u && (c->ent_masc >> c->nparam)) NAO("entradas fuera de las declaradas");
        if (c->namost > 1u && !x->tab) NAO("varias texturas sin tabla");
    } else {
        if ((c->flags & ~(G4V4_F_TAB | G4V4_F_ATAB)) || !c->nparam || c->ent_masc) NAO("banderas de vertices que no valen");
        if (c->namost && !x->tab) NAO("texturas en vertices sin tabla");
        if (x->atab && !c->natrib) NAO("tabla de atributos sin atributos");
    }
    if (x->tab && !c->namost) NAO("tabla sin texturas");
    x->cf_lim = x->tab ? G4V4_S_TAB : G4V4_S_FIM;
    const uint32_t *w = (const uint32_t *)(const void *)((const uint8_t *)blob + sizeof *c);
    unsigned n = c->ndw, ult = 0;
    if (w[n]) NAO("sin el cero final");
    for (unsigned k = 0; k < sizeof ini; k++) ini[k] = 0;
    while (i < n) {
        uint32_t a = w[i], b = i + 1u < n ? w[i + 1u] : 0u;
        unsigned tam = 1;
        ini[i >> 3] |= (uint8_t)(1u << (i & 7u));
        ult = i;
        if (!(a >> 31)) {
            unsigned op = a >> 25, vdst = (a >> 17) & 0xFFu, s0 = a & 0x1FFu;
            if (op == 0x3Fu) {                                  /* VOP1 */
                unsigned o1 = (a >> 9) & 0xFFu;
                if (!vop1_ok(o1) || !vg(x, vdst, 1)) NAO("VOP1 que no se admite");
                if (s0 == 0xFAu) { if (o1 != 0x01u || i + 1u >= n || !dpp_ok(x, b)) NAO("DPP que no se admite"); tam = 2; }
                else { if (!op9(x, s0, 1)) NAO("operando de VOP1"); if (s0 == 255u) tam = 2; }
            } else if (op == 0x3Eu) {                           /* VOPC */
                unsigned oc = (a >> 17) & 0xFFu, v1 = (a >> 9) & 0xFFu;
                if (!(cmp_ok(oc) || (oc == 0xCDu && x->fs)) || !vg(x, v1, 1) || !op9(x, s0, 1)) NAO("VOPC que no se admite");
                if (s0 == 255u) tam = 2;
            } else {                                            /* VOP2 */
                unsigned v1 = (a >> 9) & 0xFFu;
                if (!vop2_ok(op) || !vg(x, vdst, 1) || !vg(x, v1, 1)) NAO("VOP2 que no se admite");
                if (s0 == 0xFAu) { if (op != 0x02u || i + 1u >= n || !dpp_ok(x, b)) NAO("DPP que no se admite"); tam = 2; }
                else { if (!op9(x, s0, 1)) NAO("operando de VOP2"); if (s0 == 255u) tam = 2; }
            }
        } else if ((a >> 23) == 0x17Du) {                       /* SOP1 */
            unsigned sdst = (a >> 16) & 0x7Fu, op = (a >> 8) & 0xFFu, s0 = a & 0xFFu;
            if (!at_fechar(x, i)) NAO("instruccion escalar antes de cargar y esperar los atributos");
            if (op == 0x00u) {                                  /* s_mov_b32: M0 = máscara de primitivas, o un contador = literal */
                if (sdst == 124u && s0 == G4V4_S_USER && x->fs) { }
                else if (s_cont(x, sdst) && s0 == 255u) tam = 2;
                else NAO("s_mov_b32 que no se admite");
            } else if (op == 0x01u) {                           /* s_mov_b64 entre EXEC, cero y las máscaras */
                if (!s_masc_ou_exec(x, sdst) || !(s0 == 128u || s_masc_ou_exec(x, s0))) NAO("s_mov_b64 que no se admite");
            } else if (op == 0x07u) { if (sdst != 126u || s0 != 126u) NAO("s_wqm_b64 que no se admite"); }
            else if (op == 0x20u) { if (!s_masc(x, sdst) || s0 != 106u) NAO("s_and_saveexec_b64 que no se admite"); }
            else NAO("SOP1 que no se admite");
        } else if ((a >> 23) == 0x17Eu) {                       /* SOPC */
            if (!at_fechar(x, i)) NAO("instruccion escalar antes de cargar y esperar los atributos");
            if (((a >> 16) & 0x7Fu) != 0x01u || !s_cont(x, a & 0xFFu) || ((a >> 8) & 0xFFu) != 128u) NAO("SOPC que no se admite");
        } else if ((a >> 23) == 0x17Fu) {                       /* SOPP */
            unsigned op = (a >> 16) & 0x7Fu;
            if (op == 0x04u || op == 0x09u) {
                int alvo = (int)i + 1 + (int)(int16_t)(a & 0xFFFFu);
                if (alvo < 0 || (unsigned)alvo >= n || nsaltos >= 256u) NAO("salto fuera del programa");
                if (x->tab && !pronta) NAO("salto antes de cargar la tabla");
                if (!at_fechar(x, i)) NAO("salto antes de cargar y esperar los atributos");
                salto_de[nsaltos] = (uint16_t)i; salto_a[nsaltos++] = (uint16_t)alvo;
            } else if (op == 0x0Cu) {
                /* s_waitcnt con lgkmcnt(0) (bits 11:8) tras cargar todas las entradas de la tabla: ya se pueden usar */
                if (x->tab && !pronta && !((a >> 8) & 0xFu) && carregado == (1u << (2u * c->namost)) - 1u) pronta = 1;
                /* D685: lo mismo con los V# de los atributos; y vmcnt(0) (bits 3:0): las lecturas de los atributos terminaron */
                if (x->atab && x->at_fase == 0u && !((a >> 8) & 0xFu) && x->at_carr == (1u << c->natrib) - 1u) x->at_fase = 1u;
                if (!(a & 0xFu)) x->at_pend = 0;
            } else if (op == 0x01u) {
                if (!at_fechar(x, i)) NAO("fin del programa antes de cargar y esperar los atributos");
            } else NAO("SOPP que no se admite");
        } else if ((a >> 30) == 2u) {                           /* SOP2 */
            unsigned op = (a >> 23) & 0x7Fu, sdst = (a >> 16) & 0x7Fu, s1 = (a >> 8) & 0xFFu, s0 = a & 0xFFu;
            if (!at_fechar(x, i)) NAO("instruccion escalar antes de cargar y esperar los atributos");
            if (op == 0x02u) { if (!s_cont(x, sdst) || s0 != sdst || s1 != 193u) NAO("s_add_i32 que no se admite"); }
            else if (op == 0x0Fu || op == 0x11u || op == 0x13u) {
                if (!s_masc_ou_exec(x, sdst) || !s_masc_ou_exec(x, s0) || !s_masc_ou_exec(x, s1)) NAO("operacion de mascaras que no se admite");
            } else NAO("SOP2 que no se admite");
        } else {
            unsigned f = a >> 26;
            tam = 2;
            if (i + 1u >= n) NAO("instruccion cortada");
            if (f == 0x34u) {                                   /* VOP3 */
                unsigned op = (a >> 16) & 0x3FFu, vdst = a & 0xFFu, s0 = b & 0x1FFu, s1 = (b >> 9) & 0x1FFu, s2 = (b >> 18) & 0x1FFu;
                if ((a & 0xF800u) || ((b >> 27) & 3u)) NAO("VOP3 con saturacion o escala");
                if (op == 0x100u) { if (!vg(x, vdst, 1) || !op9(x, s0, 0) || !op9(x, s1, 0) || s2 != 106u) NAO("v_cndmask que no se admite"); }
                else if (op >= 0x101u && op < 0x140u) { if (!vop2_ok(op - 0x100u) || !vg(x, vdst, 1) || !op9(x, s0, 0) || !op9(x, s1, 0) || s2) NAO("VOP3 (VOP2) que no se admite"); }
                else if (op >= 0x140u && op < 0x180u) { if (!vop1_ok(op - 0x140u) || !vg(x, vdst, 1) || !op9(x, s0, 0) || s1 || s2) NAO("VOP3 (VOP1) que no se admite"); }
                else if (op < 0x100u) { if (!cmp_ok(op) || vdst != 106u || !op9(x, s0, 0) || !op9(x, s1, 0) || s2) NAO("VOP3 (VOPC) que no se admite"); }
                else if (op == 0x296u) { if (!x->fs || !vg(x, vdst, 1) || !op9(x, s0, 0) || !op9(x, s1, 0) || s2) NAO("v_cvt_pkrtz que no se admite"); }
                else NAO("VOP3 que no se admite");
                tam = 2;
            } else if (f == 0x35u) {                            /* VINTRP: una sola palabra */
                unsigned vdst = (a >> 18) & 0xFFu, op = (a >> 16) & 3u, attr = (a >> 10) & 0x3Fu, vs = a & 0xFFu;
                tam = 1;
                if (!x->fs || op > 1u || vs != op || !vg(x, vdst, 1) || attr >= G4V4_MAX_VARY || !((c->ent_masc >> attr) & 1u)) NAO("v_interp que no se admite");
            } else if (f == 0x31u) {                            /* EXP */
                unsigned en = a & 0xFu, dest = (a >> 4) & 0x3Fu, compr = (a >> 10) & 1u, done = (a >> 11) & 1u, vm = (a >> 12) & 1u;
                if ((a & 0x03FFE000u) || en != 0xFu) NAO("exportacion que no se admite");
                for (unsigned k = 0; k < 4u; k++) if (!vg(x, (b >> (8u * k)) & 0xFFu, 1)) NAO("exportacion de un registro sin declarar");
                if (x->fs) { if (dest != 0u || !compr || !done || !vm) NAO("exportacion de fragmentos que no es el color"); }
                else if (compr || vm || !((dest == 12u && done) || (dest >= 32u && dest < 32u + c->nparam && !done))) NAO("exportacion de vertices que no se admite");
            } else if (f == 0x30u) {                            /* SMEM: los descriptores de la tabla */
                unsigned op = (a >> 18) & 0xFFu, imm = (a >> 17) & 1u, sdata = (a >> 6) & 0x7Fu, sbase = (a & 0x3Fu) << 1, k;
                if (!x->fs && x->atab && sbase == G4V4_S_VERT) {
                    /* D685: el V# del atributo k, de la tabla de atributos, a s[24 + 4 k : ...], solo al principio */
                    if (x->at_fase != 0u || op != 2u || !imm || (a & 0x0001E000u) || sdata < G4V4_S_ATR || (sdata - G4V4_S_ATR) % 4u ||
                        (k = (sdata - G4V4_S_ATR) / 4u) >= c->natrib || b != G4V4_ATR_BYTES * k) NAO("carga de un V# que no es de la tabla de atributos");
                    x->at_carr |= 1u << k;
                    if (i + tam > n) NAO("instruccion cortada");
                    i += tam;
                    continue;
                }
                if (!at_fechar(x, i)) NAO("tabla de texturas antes de cargar y esperar los atributos");
                if (!x->tab || pronta || !imm || (a & 0x0001E000u) || sbase != (x->fs ? G4V4_S_TEX_PS : G4V4_S_TAB_VS) || (b >> 20)) NAO("SMEM que no se admite");
                if (op == 3u && sdata >= G4V4_S_TAB && !((sdata - G4V4_S_TAB) % 12u) && (k = (sdata - G4V4_S_TAB) / 12u) < c->namost && b == G4V4_TAB_BYTES * k)
                    carregado |= 1u << (2u * k);
                else if (op == 2u && sdata >= G4V4_S_TAB + 8u && !((sdata - G4V4_S_TAB - 8u) % 12u) && (k = (sdata - G4V4_S_TAB - 8u) / 12u) < c->namost &&
                         b == G4V4_TAB_BYTES * k + 32u)
                    carregado |= 2u << (2u * k);
                else NAO("carga de un descriptor que no es de la tabla");
            } else if (f == 0x38u) {                            /* MUBUF: solo buffer_load_format_xyzw con índice */
                unsigned op = (a >> 18) & 0x7Fu, desl = a & 0xFFFu, vaddr = b & 0xFFu, vdata = (b >> 8) & 0xFFu, rs = ((b >> 16) & 0x1Fu) << 2, so = b >> 24;
                if (op != 3u || (a & 0x0203F000u) != 0x2000u || ((b >> 21) & 7u) || so != 128u || !vg(x, vdata, 4) || !vg(x, vaddr, 1)) NAO("MUBUF que no se admite");
                if (x->fs) { if (rs != G4V4_S_UNI_PS || desl) NAO("carga de fragmentos que no es de los uniformes"); }
                else if (x->atab && rs >= G4V4_S_ATR && rs < G4V4_S_ATR + 4u * G4V4_MAX_ATRIB) {
                    /* D685: un atributo con su V# ya cargado, en el prólogo */
                    unsigned k = (rs - G4V4_S_ATR) / 4u;
                    if (x->at_fase != 1u || k >= c->natrib || desl || vaddr != 0u) NAO("carga de un atributo fuera del prologo o de los declarados");
                    x->at_pend = 1;
                }
                else if (rs == G4V4_S_VERT) { if (x->atab || (desl & 15u) || desl / 16u >= c->natrib || vaddr != 0u) NAO("carga de un atributo fuera de los declarados"); }
                else if (rs != G4V4_S_UNI_VS || desl) NAO("carga de vertices que no se admite");
            } else if (f == 0x3Cu) {                            /* MIMG: solo muestreos */
                unsigned op = (a >> 18) & 0x7Fu, vaddr = b & 0xFFu, vdata = (b >> 8) & 0xFFu, rs = ((b >> 16) & 0x1Fu) << 2, ss = ((b >> 21) & 0x1Fu) << 2;
                if ((a & 0x0203F0FFu) || ((a >> 8) & 0xFu) != 0xFu || (b >> 26) || !vg(x, vdata, 4) || !vg(x, vaddr, 3)) NAO("MIMG que no se admite");
                if (!(op == 0x24u || op == 0x27u || (x->fs && (op == 0x20u || op == 0x25u)))) NAO("muestreo que no se admite");
                if (x->tab) { if (rs < G4V4_S_TAB || (rs - G4V4_S_TAB) % 12u || (rs - G4V4_S_TAB) / 12u >= c->namost || ss != rs + 8u) NAO("muestreo con un descriptor que no es de la tabla");
                              if (!pronta) NAO("muestreo antes de cargar y esperar la tabla"); }
                else if (!x->fs || c->namost != 1u || rs != G4V4_S_TEX_PS || ss != G4V4_S_AMO_PS) NAO("muestreo con un descriptor que no es el del driver");
            } else NAO("formato de instruccion que no se admite");
        }
        if (i + tam > n) NAO("instruccion cortada");
        i += tam;
    }
    i = ult;
    if (w[ult] != 0xBF810000u) NAO("no acaba en s_endpgm");
    for (unsigned k = 0; k < nsaltos; k++) {
        i = salto_de[k];
        if (!((ini[salto_a[k] >> 3] >> (salto_a[k] & 7u)) & 1u)) NAO("salto al medio de una instruccion");
        if (x->atab && salto_a[k] < x->at_fim) NAO("salto dentro del prologo de los atributos");
    }
    if (x->atab && x->at_fase != 2u) { i = ult; NAO("el prologo de los atributos no se cierra"); }
    if (m && nm > 0) m[0] = 0;
    return 1;
}

/* ------------------------------------------------------------------------------------------------ conversiones */

uint32_t g4v4_f_de_double(uint32_t lo, uint32_t hi)
{
    uint32_t sinal = hi & 0x80000000u, e = (hi >> 20) & 0x7FFu;
    if (!e) return sinal;
    int ex = (int)e - 1023;
    if (ex > 127) return sinal | 0x7F7FFFFFu;
    if (ex < -126) return sinal;
    return sinal | (uint32_t)(ex + 127) << 23 | (hi & 0xFFFFFu) << 3 | lo >> 29;
}

uint32_t g4v4_unorm8(uint32_t f)
{
    if ((f >> 31) || !(f << 1)) return 0;
    if (f >= 0x3F800000u) return 255;
    uint32_t e = f >> 23, sh;
    if (!e) return 0;
    sh = 23u + (127u - e);                      /* valor = mantisa / 2^sh */
    if (sh > 40u) return 0;
    uint64_t x = (uint64_t)((f & 0x7FFFFFu) | 0x800000u) * 255u;
    return (uint32_t)((x + (1ull << (sh - 1u))) >> sh);
}

uint32_t g4v4_f_pot2(uint32_t f, int k)
{
    int e = (int)((f >> 23) & 0xFFu);
    if (!e || e == 255) return f;
    e += k;
    if (e <= 0) return f & 0x80000000u;
    if (e >= 255) return (f & 0x80000000u) | 0x7F7FFFFFu;
    return (f & 0x807FFFFFu) | (uint32_t)e << 23;
}

uint32_t g4v4_f_meio(int32_t v)
{
    return v < 0 ? 0x80000000u | gcn3d_f_razao((uint32_t)(-(int64_t)v), 2) : gcn3d_f_razao((uint32_t)v, 2);
}

void g4v4_vista(int32_t x, int32_t y, int32_t l, int32_t a, uint32_t z_escala, uint32_t z_trasl, uint32_t vp[6])
{
    /* Las filas del destino son la y de GL (sin dar la vuelta): x = ndc.x * l/2 + (x + l/2), y lo mismo. */
    vp[0] = g4v4_f_meio(l); vp[1] = g4v4_f_meio(2 * x + l);
    vp[2] = g4v4_f_meio(a); vp[3] = g4v4_f_meio(2 * y + a);
    vp[4] = z_escala; vp[5] = z_trasl;
}

/* ------------------------------------------------------------------------------------------------ texturas */

static uint32_t pot2(uint32_t v) { uint32_t p = 1; while (p < v) p <<= 1; return p; }

bool g4v4_disposicao(uint32_t larg, uint32_t alt, uint32_t niveis, g4v4_disp_t *o) { return g4v4_disposicao_v(larg, alt, niveis, 0, o); }

bool g4v4_disposicao_v(uint32_t larg, uint32_t alt, uint32_t niveis, uint32_t variante, g4v4_disp_t *o)
{
    static const uint8_t alin[4] = { 16, 64, 8, 1 };   /* 16 píxeles = 64 bytes: lo que se midió en el 745 G3 (D642, addenda) */
    uint32_t ap = alin[G4V4_VAR_PASSO(variante)], af = variante & G4V4_VAR_FILAS1 ? 1u : 4u;
    if (!o || !larg || !alt || larg > 8192u || alt > 8192u || !niveis || niveis > G4V4_NIVEIS) return false;
    uint32_t l0 = niveis > 1u ? pot2(larg) : larg, a0 = niveis > 1u ? pot2(alt) : alt, p0 = (l0 + 63u) & ~63u, off = 0;
    /* Los niveles de menos de 4 píxeles de lado no se guardan: su sitio en el hardware no cuadró con ninguna regla
     * sencilla en el 745 G3 (D642, addenda); la GPU se queda en el último de 4 o más. */
    if (!(variante & G4V4_VAR_FILAS1)) while (niveis > 1u && ((l0 >> (niveis - 1u)) < 4u || (a0 >> (niveis - 1u)) < 4u)) niveis--;
    o->niveis = niveis;
    for (uint32_t n = 0; n < G4V4_NIVEIS; n++) { o->off[n] = 0; o->passo_px[n] = 0; o->filas[n] = 0; }
    for (uint32_t n = 0; n < niveis; n++) {
        uint32_t p = n ? (variante & G4V4_VAR_DE_LARG ? l0 : p0) >> n : p0, a = n ? a0 >> n : a0;
        if (!p) p = 1;
        if (!a) a = 1;
        if (n) { p = (pot2(p) + ap - 1u) & ~(ap - 1u); a = (pot2(a) + af - 1u) & ~(af - 1u); }
        else a = (a + 7u) & ~7u;
        o->off[n] = off; o->passo_px[n] = p; o->filas[n] = a;
        off += p * a * 4u;
    }
    o->bytes = off;
    return true;
}

#define SEL4(x, y, z, w) ((uint32_t)(x) | (uint32_t)(y) << 3 | (uint32_t)(z) << 6 | (uint32_t)(w) << 9)

void g4v4_tdesc(uint32_t d[8], uint64_t mc, uint32_t larg, uint32_t alt, uint32_t passo_px, uint32_t niveis, bool pow2)
{
    /* Como gcn3d_tdesc (D638: B G R A en memoria, lineal alineada, índice 8, 2D) más LAST_LEVEL y POW2_PAD. */
    if (!niveis) niveis = 1;
    d[0] = (uint32_t)(mc >> 8);
    d[1] = ((uint32_t)(mc >> 40) & 0xFFu) | 10u << 20;
    d[2] = ((larg - 1u) & 0x3FFFu) | ((alt - 1u) & 0x3FFFu) << 14 | 4u << 28;
    d[3] = SEL4(6, 5, 4, 7) | ((niveis - 1u) & 0xFu) << 16 | 8u << 20 | (pow2 ? 1u << 25 : 0u) | 9u << 28;
    d[4] = ((passo_px - 1u) & 0x3FFFu) << 13;
    d[5] = d[6] = d[7] = 0;
}

void g4v4_sdesc(uint32_t d[4], uint32_t env_s, uint32_t env_t, bool lin_mag, bool lin_min, uint32_t mip, uint32_t niveis)
{
    static const uint8_t env[3] = { 0 /* WRAP */, 2 /* CLAMP_LAST_TEXEL */, 1 /* MIRROR */ };
    if (niveis < 2u || mip > 2u) mip = 0;
    d[0] = env[env_s > 2u ? 1u : env_s] | (uint32_t)env[env_t > 2u ? 1u : env_t] << 3 | 2u << 6 | 1u << 31;
    d[1] = (mip ? ((niveis - 1u) << 8) & 0xFFFu : 0u) << 12;              /* MIN_LOD 0, MAX_LOD = el último nivel (8 bits de fracción) */
    d[2] = (lin_mag ? 1u : 0u) << 20 | (lin_min ? 1u : 0u) << 22 | mip << 26 | 1u << 29 | 1u << 30 | 1u << 31;
    d[3] = 0;
}

/* ------------------------------------------------------------------------------------------------ D685: los atributos */

uint32_t g4v4_atrib_bytes(uint32_t comps, uint32_t fmt)
{
    if (comps < 1u || comps > 4u) return 0;
    return fmt == G4V4_AT_UNORM8 ? (comps == 3u ? 4u : comps) : 4u * comps;
}

bool g4v4_vdesc_atrib(uint32_t d[4], uint64_t mc, uint32_t bytes, uint32_t passo, uint32_t comps, uint32_t fmt)
{
    /* SQ_BUF_RSRC_WORD3 (gfx8): DST_SEL x, y, z, w (4-7 = el canal; 0 = 0, 1 = 1), NUM_FORMAT (0 UNORM, 7 FLOAT) y
     * DATA_FORMAT (1 = 8, 3 = 8_8, 10 = 8_8_8_8; 4 = 32, 11 = 32_32, 13 = 32_32_32, 14 = 32_32_32_32), como gcn3d_vdesc. */
    static const uint8_t df_f[5] = { 0, 4, 11, 13, 14 }, df_u[5] = { 0, 1, 3, 10, 10 };
    if (!mc || (mc >> 48) || comps < 1u || comps > 4u || fmt > G4V4_AT_UNORM8 || passo > 0x3FFFu) return false;
    /* alineación al tamaño del formato (1, 2 o 4 bytes; 8_8_8_8 y los de 32 bits, a 4), como pide la ISA para los
     * buffer_load_format: los de bytes desalineados los convierte la libsgl (ativo 1) */
    uint32_t al = fmt == G4V4_AT_FLOAT || comps >= 3u ? 4u : comps;
    if ((mc & (al - 1u)) || (passo & (al - 1u))) return false;
    uint32_t sel = 4u | (comps > 1u ? 5u : 0u) << 3 | (comps > 2u ? 6u : 0u) << 6 | (comps > 3u ? 7u : 1u) << 9;
    d[0] = (uint32_t)mc;
    d[1] = ((uint32_t)(mc >> 32) & 0xFFFFu) | passo << 16;
    d[2] = bytes;
    d[3] = sel | (fmt == G4V4_AT_FLOAT ? 7u : 0u) << 12 | (uint32_t)(fmt == G4V4_AT_FLOAT ? df_f[comps] : df_u[comps]) << 15;
    return true;
}

/* ------------------------------------------------------------------------------------------------ D685: huecos libres */

void g4v4_livres_iniciar(g4v4_livres_t *L, g4v4_faixa_t *mem, uint32_t max, uint32_t total)
{
    L->l = mem; L->max = max; L->n = 0;
    if (total && max) { L->l[0] = (g4v4_faixa_t){ 0, total }; L->n = 1; }
}

bool g4v4_livres_tomar(g4v4_livres_t *L, uint32_t tam, uint32_t *off)
{
    if (!tam) return false;
    for (uint32_t i = 0; i < L->n; i++) {
        if (L->l[i].tam < tam) continue;
        *off = L->l[i].off;
        L->l[i].off += tam; L->l[i].tam -= tam;
        if (!L->l[i].tam) { for (uint32_t k = i; k + 1u < L->n; k++) L->l[k] = L->l[k + 1u]; L->n--; }
        return true;
    }
    return false;
}

bool g4v4_livres_por(g4v4_livres_t *L, uint32_t off, uint32_t tam)
{
    if (!tam) return true;
    uint32_t i = 0;
    while (i < L->n && L->l[i].off < off) i++;
    bool antes = i > 0 && L->l[i - 1u].off + L->l[i - 1u].tam == off, depois = i < L->n && off + tam == L->l[i].off;
    if (antes && depois) {
        L->l[i - 1u].tam += tam + L->l[i].tam;
        for (uint32_t k = i; k + 1u < L->n; k++) L->l[k] = L->l[k + 1u];
        L->n--;
    } else if (antes) L->l[i - 1u].tam += tam;
    else if (depois) { L->l[i].off = off; L->l[i].tam += tam; }
    else if (L->n < L->max) {
        for (uint32_t k = L->n; k > i; k--) L->l[k] = L->l[k - 1u];
        L->l[i] = (g4v4_faixa_t){ off, tam };
        L->n++;
    } else return false;
    return true;
}

/* ------------------------------------------------------------------------------------------------ el dibujo */

#define RSRC1_V4(nvgpr) (0x002C0000u | 12u << 6 | ((((nvgpr) < 4u ? 4u : (nvgpr)) - 1u) / 4u))   /* 104 SGPR */
#define TL_SEM_JANELA 0x80000000u

static bool mc_ok(uint64_t mc, uint32_t alin) { return mc && !(mc & (alin - 1u)) && !(mc >> 40); }

bool g4v4_desenho(gcn_pm4_t *b, const g4v4_des_t *q, bool tem_z)
{
    /* Los factores de gpu3d_v4_estado_t -> CB_BLEND0_CONTROL (13, 14, 19 y 20: el color y el alfa constantes). */
    static const uint8_t fat[15] = { 0, 1, 2, 3, 8, 9, 4, 5, 6, 7, 13, 14, 19, 20, 10 }, eq[3] = { 0, 1, 4 };
    static const uint8_t prim[3] = { GCN_PRIM_TRIANGULOS, GCN_PRIM_TIRA, GCN_PRIM_ABANICO };
    if (!q || !q->vs || !q->ps || q->vs->tipo != 0u || q->ps->tipo != 1u || !mc_ok(q->vs_mc, 256) || !mc_ok(q->ps_mc, 256) || q->modo > 2u ||
        q->n < 3u || q->z_func > 7u || q->src_rgb > 14u || q->dst_rgb > 14u || q->src_a > 14u || q->dst_a > 14u || q->eq_rgb > 2u || q->eq_a > 2u ||
        !q->vs->nparam || q->vs->nparam > G4V4_MAX_VARY || q->ps->nparam > G4V4_MAX_VARY || q->tx1 < q->tx0 || q->ty1 < q->ty0 ||
        (q->vs->natrib && (!mc_ok(q->vert_mc, 4) || !q->vert_bytes)) || (q->idx_mc && !mc_ok(q->idx_mc, q->idx32 ? 4 : 2))) {
        b->erro = true;
        return false;
    }
    uint32_t d[16], ps_en = 0x2u | (q->ps->flags & G4V4_F_POS ? 0xF00u : 0u) | (q->ps->flags & G4V4_F_FACE ? 0x1000u : 0u);
    uint32_t mez = !q->mez ? 0u : 1u << 30 | 1u << 29 | fat[q->src_rgb] | (uint32_t)eq[q->eq_rgb] << 5 | (uint32_t)fat[q->dst_rgb] << 8 |
                   (uint32_t)fat[q->src_a] << 16 | (uint32_t)eq[q->eq_a] << 21 | (uint32_t)fat[q->dst_a] << 24;
    const uint32_t tj[2] = { TL_SEM_JANELA | (uint32_t)q->ty0 << 16 | q->tx0, (uint32_t)q->ty1 << 16 | q->tx1 };
    /* El desplazamiento de polígonos como radeonsi (si_state.c): la escala x 16; las unidades x 2 (Z de 24) o x 4 (de 16). */
    const uint32_t po[6] = { q->zbits == 16u ? 0xF0u : 0xE8u, 0, g4v4_f_pot2(q->off_fator, 4), g4v4_f_pot2(q->off_unid, q->zbits == 16u ? 2 : 1),
                             g4v4_f_pot2(q->off_fator, 4), g4v4_f_pot2(q->off_unid, q->zbits == 16u ? 2 : 1) };
    bool off = q->off_on && tem_z;
    uint32_t in[G4V4_MAX_VARY];
    for (uint32_t k = 0; k < G4V4_MAX_VARY; k++) in[k] = k < q->vs->nparam ? k : 0x20u;   /* lo que el VS no exporta: el valor por defecto (0) */
    const uint32_t vsp[2] = { (uint32_t)(q->vs_mc >> 8), (uint32_t)(q->vs_mc >> 40) }, psp[2] = { (uint32_t)(q->ps_mc >> 8), (uint32_t)(q->ps_mc >> 40) };
    const uint32_t vsr[2] = { RSRC1_V4(q->vs->nvgpr), G4V4_S_USER << 1 }, psr[2] = { RSRC1_V4(q->ps->nvgpr), G4V4_S_USER << 1 };
    bool ok = gcn_pm4_reg(b, 0xA200u, tem_z && q->z_on ? 2u | (q->z_escrita ? 4u : 0u) | (uint32_t)q->z_func << 4 : 0u) &&
              gcn_pm4_reg(b, 0xA203u, 0x10u | (q->ps->flags & G4V4_F_KILL ? 0x40u : 0u)) &&
              gcn_pm4_reg(b, 0xA1E0u, mez) && gcn_pm4_regs(b, 0xA105u, q->cor_mez, 4) && gcn_pm4_reg(b, 0xA08Eu, q->mascara & 0xFu) &&
              gcn_pm4_regs(b, 0xA094u, tj, 2) && gcn_pm4_reg(b, 0xA204u, 1u << 24) && gcn_pm4_regs(b, 0xA10Fu, q->vp, 6) &&
              gcn_pm4_reg(b, 0xA205u, (q->frente_ccw ? 1u << 2 : 0u) | (q->cull & 3u) | (off ? 1u << 11 | 1u << 12 : 0u)) &&
              gcn_pm4_regs(b, 0xA2DEu, po, 6) &&
              gcn_pm4_regs(b, 0xA191u, in, G4V4_MAX_VARY) && gcn_pm4_reg(b, 0xA1B1u, (q->vs->nparam - 1u) << 1) &&
              gcn_pm4_reg(b, 0xA1B3u, ps_en) && gcn_pm4_reg(b, 0xA1B4u, ps_en) && gcn_pm4_reg(b, 0xA1B6u, q->ps->nparam ? q->ps->nparam : 1u) &&
              gcn_pm4_reg(b, 0xA1B8u, q->ps->flags & G4V4_F_FACE ? 1u << 24 : 0u) &&
              gcn_pm4_regs(b, GCN_mmSPI_SHADER_PGM_LO_VS, vsp, 2) && gcn_pm4_regs(b, 0x2C4Au, vsr, 2) &&
              gcn_pm4_regs(b, GCN_mmSPI_SHADER_PGM_LO_PS, psp, 2) && gcn_pm4_regs(b, 0x2C0Au, psr, 2);
    if (!ok) return false;
    /* Los SGPR de usuario del VS: vértices, uniformes y la tabla de texturas. */
    for (uint32_t k = 0; k < 16u; k++) d[k] = 0;
    if (q->vs->natrib && (q->vs->flags & G4V4_F_ATAB)) {
        /* D685: la dirección de la tabla de V# de los atributos (el programa los carga con s_load_dwordx4) */
        if ((q->vert_mc & 15u) || q->vert_bytes < G4V4_ATR_BYTES * q->vs->natrib) { b->erro = true; return false; }
        d[G4V4_S_VERT] = (uint32_t)q->vert_mc; d[G4V4_S_VERT + 1u] = (uint32_t)(q->vert_mc >> 32);
    } else if (q->vs->natrib) gcn3d_vdesc(d + G4V4_S_VERT, q->vert_mc, q->vert_bytes, 16u * q->vs->natrib, GCN3D_FMT_FLOAT4);
    if (q->uni_bytes[0]) { if (!mc_ok(q->uni_mc[0], 4)) { b->erro = true; return false; } gcn3d_vdesc(d + G4V4_S_UNI_VS, q->uni_mc[0], q->uni_bytes[0], 16, GCN3D_FMT_FLOAT4); }
    if (q->vs->flags & G4V4_F_TAB) {
        if (!mc_ok(q->tab_mc[0], 4)) { b->erro = true; return false; }
        d[G4V4_S_TAB_VS] = (uint32_t)q->tab_mc[0]; d[G4V4_S_TAB_VS + 1u] = (uint32_t)(q->tab_mc[0] >> 32);
    }
    if (!gcn_pm4_regs(b, 0x2C4Cu, d, 16)) return false;
    /* Los del PS: la textura (o la tabla) y los uniformes. */
    for (uint32_t k = 0; k < 16u; k++) d[k] = 0;
    if (q->ps->flags & G4V4_F_TAB) {
        if (!mc_ok(q->tab_mc[1], 4)) { b->erro = true; return false; }
        d[G4V4_S_TEX_PS] = (uint32_t)q->tab_mc[1]; d[G4V4_S_TEX_PS + 1u] = (uint32_t)(q->tab_mc[1] >> 32);
    } else if (q->ps->namost) {
        for (uint32_t k = 0; k < 8u; k++) d[G4V4_S_TEX_PS + k] = q->tex[k];
        for (uint32_t k = 0; k < 4u; k++) d[G4V4_S_AMO_PS + k] = q->amo[k];
    }
    if (q->uni_bytes[1]) { if (!mc_ok(q->uni_mc[1], 4)) { b->erro = true; return false; } gcn3d_vdesc(d + G4V4_S_UNI_PS, q->uni_mc[1], q->uni_bytes[1], 16, GCN3D_FMT_FLOAT4); }
    return gcn_pm4_regs(b, 0x2C0Cu, d, 16) && gcn_pm4_reg_idx(b, GCN_mmVGT_PRIMITIVE_TYPE, 1, prim[q->modo]) &&
           (q->idx_mc ? gcn_pm4_desenhar_idx_t(b, q->idx_mc, q->n, q->n, q->idx32) : gcn_pm4_desenhar(b, q->n));
}

bool g4v4_sair(gcn_pm4_t *b, const gcn3d_alvo_t *a)
{
    /* Lo que el estado fijo de v1-v3 (gcn3d_base) tenía y un dibujo v4 cambió: las entradas del PS, la cuenta de
     * parámetros, el color constante de la mezcla; y el rasterizador (recorte, descarte, vista y 2/W, 2/H). */
    static const uint32_t in[3] = { 0, 1, 2 }, zero[4] = { 0, 0, 0, 0 };
    return gcn3d_v3_sair(b, a) && gcn_pm4_regs(b, 0xA191u, in, 3) && gcn_pm4_reg(b, 0xA1B1u, 2u << 1) && gcn_pm4_reg(b, 0xA1B3u, 2u) &&
           gcn_pm4_reg(b, 0xA1B4u, 2u) && gcn_pm4_reg(b, 0xA1B6u, 3u) && gcn_pm4_reg(b, 0xA1B8u, 0u) && gcn_pm4_regs(b, 0xA105u, zero, 4);
}
