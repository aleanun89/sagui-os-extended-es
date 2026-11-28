// SPDX-License-Identifier: GPL-2.0-or-later
/* r600_v4_pacotes.c - gpu3d v4 (D491) en las Radeon R6xx/R7xx: lógica pura (se prueba también en el PC con
 * -DR600_ANFITRION): comprobar los programas que manda la libsgl, poner el formato de las lecturas de vértices,
 * la disposición de las texturas con niveles y caras, y los paquetes del estado de ES 2.0 de un dibujo.
 * Referencias (solo números y reglas; el código es propio): Mesa (src/gallium/drivers/r600: r600_sq.h, r600d.h,
 * r600_state.c, r600_state_common.c; MIT), radeon de Linux 6.6 (r600_cs.c: r600_texture_size, r600_mip_minify;
 * cabecera MIT) y xf86-video-ati (r600_reg_r6xx.h; MIT). */
#include "r600_3d.h"

static void motivo_por(char *m, int nm, const char *s)
{
    if (!m || nm <= 0) return;
    int i = 0;
    for (; i + 1 < nm && s[i]; i++) m[i] = s[i];
    m[i] = 0;
}

/* ------------------------------------------------------------------ comprobar un programa */

/* Lo que se acepta (r6v4_validar): instrucciones de flujo de cláusulas ALU (ALU y ALU_PUSH_BEFORE, sin kcache),
 * TEX y VTX dentro del programa, saltos y bucles (LOOP_START_DX10, LOOP_END, LOOP_BREAK, LOOP_CONTINUE, JUMP, ELSE,
 * POP, NOP) a direcciones del flujo, y exportaciones solo a la pantalla (PIXEL 0 en fragmentos; POS0 y PARAM en
 * vértices). Ninguna exportación a memoria (MEM_*), ninguna llamada, ningún sombreador de geometría. Las lecturas:
 * texturas de los recursos y muestreadores 0..7 (vértices: recursos 16..23) y búferes de vértices 0..natrib-1. */
#define V_CF_NOP        0u
#define V_CF_TEX        1u
#define V_CF_VTX        2u
#define V_CF_VTX_TC     3u
#define V_CF_LOOP_END   5u
#define V_CF_LOOP_DX10  6u
#define V_CF_LOOP_CONT  8u
#define V_CF_LOOP_BRK   9u
#define V_CF_JUMP       10u
#define V_CF_ELSE       13u
#define V_CF_POP        14u
#define V_CF_EXPORT     0x27u
#define V_CF_EXPORT_DONE 0x28u

bool r6v4_validar(const void *blob, uint32_t bytes, uint32_t tipo, bool r7, char *m, int nm)
{
    const r6v4_cab_t *c = (const r6v4_cab_t *)blob;
    #define NAO(s) do { motivo_por(m, nm, (s)); return false; } while (0)
    if (bytes < sizeof *c + 8 || (bytes & 3)) NAO("tamano");
    if (c->magia != R6V4_MAGIA || c->versao != R6V4_VERSAO) NAO("no es un programa R6V4");
    if (c->tipo != tipo) NAO("etapa equivocada");
    if (((c->flags & R6V4_F_R7) != 0) != r7) NAO("codificado para otra generacion");
    if (c->npal < 2 || c->npal > (bytes - sizeof *c - 4) / 4 || sizeof *c + 4u * c->npal + 4u != bytes) NAO("palabras");
    const uint32_t *p = (const uint32_t *)(const void *)((const uint8_t *)blob + sizeof *c);
    if (p[c->npal]) NAO("sin la palabra 0 final");
    uint32_t max_gpr = tipo ? R6V4_MAX_GPR : R6V4_MAX_GPR_VS;
    if (!c->ngpr || c->ngpr > max_gpr || c->pilha > R6V4_MAX_PILHA || c->nuni > 256 || c->namost > R6V4_MAX_AMOST) NAO("recursos");
    if (!c->nparam || c->nparam > R6V4_MAX_PARAM) NAO("parametros");
    if (tipo == 0 && (c->natrib > R6V4_MAX_ATRIB || c->pos_gpr != R6V4_NADA || c->face_gpr != R6V4_NADA)) NAO("atributos");
    if (tipo == 1 && (c->natrib || (c->pos_gpr != R6V4_NADA && c->pos_gpr >= c->ngpr) || (c->face_gpr != R6V4_NADA && c->face_gpr >= c->ngpr)))
        NAO("entradas");
    if (tipo == 1 && (c->nparam > c->ngpr || (c->pos_gpr != R6V4_NADA && c->pos_gpr >= c->nparam) ||
                      (c->face_gpr != R6V4_NADA && c->face_gpr >= c->nparam))) NAO("entradas");
    /* el flujo: hasta la instrucción con END_OF_PROGRAM */
    uint32_t n64 = c->npal / 2, fim = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n64; i++) if (p[2 * i + 1] & (1u << 21)) {
        uint32_t w1 = p[2 * i + 1];
        bool alu = (w1 >> 29) & 1u;
        uint32_t inst = (w1 >> 23) & 0x7Fu;
        if (!alu && (inst == V_CF_EXPORT || inst == V_CF_EXPORT_DONE)) { fim = i; break; }
    }
    if (fim == 0xFFFFFFFFu) NAO("sin fin de programa");
    uint32_t vtx_visto = 0;           /* bit k: hay una lectura del atributo k en vtx_pal[k] */
    bool pos_exp = false, cor_exp = false;
    for (uint32_t i = 0; i <= fim; i++) {
        uint32_t w0 = p[2 * i], w1 = p[2 * i + 1];
        if ((w1 >> 29) & 1u) {                                  /* CF_ALU */
            uint32_t inst = (w1 >> 26) & 0xFu, addr = w0 & 0x3FFFFFu, cnt = ((w1 >> 18) & 0x7Fu) + 1u;
            if (inst != 8 && inst != 9) NAO("clausula ALU de un tipo no admitido");
            if ((w0 >> 22) || (w1 & 0x3FFu) || ((w1 >> 25) & 1u)) NAO("kcache o constantes alternativas");
            if (addr <= fim || addr + cnt > n64) NAO("clausula ALU fuera del programa");
            /* grupo a grupo (hasta la marca LAST, 5 ranuras como mucho) y sus literales detrás; el destino de cada
             * instrucción (sin índice) dentro de los registros del programa */
            uint32_t k = 0;
            while (k < cnt) {
                uint32_t g0 = k, lit = 0;
                for (;;) {
                    if (k >= cnt || k - g0 >= 5) NAO("grupo ALU sin final");
                    uint32_t a0 = p[2 * (addr + k)], a1 = p[2 * (addr + k) + 1];
                    bool op3 = ((a1 >> 13) & 0x1Fu) >= 8u, wm = op3 || ((a1 >> 4) & 1u);
                    if (wm && !((a1 >> 28) & 1u) && ((a1 >> 21) & 0x7Fu) >= c->ngpr) NAO("escribe fuera de sus registros");
                    uint32_t s[3] = { a0 & 0x1FFu, (a0 >> 13) & 0x1FFu, op3 ? a1 & 0x1FFu : 0u };
                    uint32_t ch[3] = { (a0 >> 10) & 3u, (a0 >> 23) & 3u, (a1 >> 10) & 3u };
                    for (int j = 0; j < 3; j++) if (s[j] == 253u && ch[j] + 1u > lit) lit = ch[j] + 1u;
                    k++;
                    if (a0 >> 31) break;
                }
                k += (lit + 1u) / 2u;
            }
            if (k != cnt) NAO("clausula ALU partida");
            continue;
        }
        uint32_t inst = (w1 >> 23) & 0x7Fu, pop = w1 & 7u;
        (void)pop;
        switch (inst) {
        case V_CF_NOP:
            break;
        case V_CF_TEX: case V_CF_VTX: case V_CF_VTX_TC: {
            uint32_t cnt = (((w1 >> 10) & 7u) | (r7 ? ((w1 >> 19) & 1u) << 3 : 0u)) + 1u, addr = w0;
            if ((addr & 1u) || addr <= fim || addr + 2u * cnt > n64) NAO("clausula de lecturas fuera del programa");
            bool vtx = inst != V_CF_TEX;
            if (vtx && tipo != 0) NAO("lectura de vertices en fragmentos");
            for (uint32_t k = 0; k < cnt; k++) {
                const uint32_t *f = &p[2 * addr + 4 * k];
                if (vtx) {
                    uint32_t vi = f[0] & 0x1Fu, ft = (f[0] >> 5) & 3u, buf = (f[0] >> 8) & 0xFFu, src = (f[0] >> 16) & 0x7Fu, dst = f[1] & 0x7Fu;
                    if (vi != 0 || ft != 0 || buf >= c->natrib || src || ((f[0] >> 23) & 1u) || dst >= c->ngpr || ((f[1] >> 7) & 1u))
                        NAO("lectura de vertices no admitida");
                    if (c->vtx_pal[buf] == 2u * addr + 4u * k) vtx_visto |= 1u << buf;
                } else {
                    uint32_t ti = f[0] & 0x1Fu, res = (f[0] >> 8) & 0xFFu, src = (f[0] >> 16) & 0x7Fu, dst = f[1] & 0x7Fu;
                    uint32_t samp = (f[2] >> 15) & 0x1Fu;
                    bool grad = ti == 7u || ti == 8u;
                    if (!(grad || (ti >= 0x10u && ti <= 0x13u))) NAO("lectura de textura no admitida");
                    if (((f[0] >> 23) & 1u) || ((f[1] >> 7) & 1u) || src >= c->ngpr || dst >= c->ngpr) NAO("registros de una lectura");
                    uint32_t r0 = tipo ? 0u : (uint32_t)R6V4_RES_TEX_VS;
                    if (!grad && (res < r0 || res >= r0 + c->namost || samp >= c->namost)) NAO("textura fuera de las del programa");
                }
            }
            break;
        }
        case V_CF_LOOP_END: case V_CF_LOOP_DX10: case V_CF_LOOP_CONT: case V_CF_LOOP_BRK: case V_CF_JUMP: case V_CF_ELSE: case V_CF_POP:
            if (w0 > fim + 1u) NAO("salto fuera del flujo");
            break;
        case V_CF_EXPORT: case V_CF_EXPORT_DONE: {
            uint32_t base = w0 & 0x1FFFu, t = (w0 >> 13) & 3u, gpr = (w0 >> 15) & 0x7Fu;
            if (((w0 >> 22) & 1u) || gpr >= c->ngpr || ((w1 >> 17) & 0xFu)) NAO("exportacion con indice o rafaga");
            if (tipo == 1) { if (t != 0 || base != 0) NAO("exportacion de fragmentos no admitida"); cor_exp = true; }
            else if (t == 1) { if (base != 60) NAO("exportacion de posicion no admitida"); pos_exp = true; }
            else if (t != 2 || base >= c->nparam) NAO("exportacion de vertices no admitida");
            break;
        }
        default:
            NAO("instruccion de flujo no admitida");
        }
    }
    if (tipo == 0 && !pos_exp) NAO("sin posicion");
    if (tipo == 1 && !cor_exp) NAO("sin color");
    for (uint32_t k = 0; k < c->natrib; k++)
        if (c->vtx_pal[k] != 0xFFFFu && !(vtx_visto & (1u << k))) NAO("lectura de atributo que no esta donde dice la cabecera");
    #undef NAO
    return true;
}

/* El formato de la lectura de un atributo de n floats (1 a 4): FMT_32_FLOAT, 32_32, 32_32_32 y 32_32_32_32; lo que
 * falta, 0 y 1 como en GL. Solo cambia la palabra 1 (DST_SEL y DATA_FORMAT). */
void r6v4_vtx_formato(uint32_t *instr, int n)
{
    static const uint32_t fmt[5] = { 0x23u, 0x0Eu, 0x1Eu, 0x30u, 0x23u };
    if (n < 1 || n > 4) n = 4;
    uint32_t sx = 0, sy = n >= 2 ? 1u : 4u, sz = n >= 3 ? 2u : 4u, sw = n >= 4 ? 3u : 5u;
    uint32_t w = instr[1] & ~((0xFFFu << 9) | (0x3Fu << 22));
    instr[1] = w | (sx << 9) | (sy << 12) | (sz << 15) | (sw << 18) | (fmt[n] << 22);
}

/* ------------------------------------------------------------------ texturas con niveles y caras */

static uint32_t pot2(uint32_t v) { uint32_t r = 1; while (r < v) r <<= 1; return r; }

/* Como r600_texture_size de Linux 6.6 para ARRAY_LINEAR_ALIGNED de 32 bits: el nivel i (i > 0) ocupa el tamaño
 * redondeado a potencia de 2 (r600_mip_minify), con el paso alineado a «alin» texels y las filas sin alinear; las caras de un
 * nivel van seguidas; el nivel 1 empieza alineado al grupo (base_align) y los siguientes, seguidos. */
void r6v4_tex_disposicao(r6v4_tex_t *t, int larg, int alt, int niveis, int faces, int alin, uint32_t grupo)
{
    uint32_t off = 0;
    t->niveis = niveis;
    t->faces = faces;
    for (int i = 0; i < niveis; i++) {
        uint32_t w = (uint32_t)larg >> i, h = (uint32_t)alt >> i;
        if (!w) w = 1;
        if (!h) h = 1;
        t->larg[i] = w; t->alt[i] = h;
        if (i > 0) { w = pot2(w); h = pot2(h); }
        uint32_t passo = (w + (uint32_t)alin - 1u) / (uint32_t)alin * (uint32_t)alin;
        t->passo[i] = passo;
        t->face_bytes[i] = passo * h * 4u;
        if (i <= 1) off = (off + grupo - 1u) / grupo * grupo;
        t->off[i] = off;
        off += t->face_bytes[i] * (uint32_t)faces;
    }
    t->total = off;
}

/* ------------------------------------------------------------------ paquetes del dibujo */

static void sync4(r6_lote_t *l, uint32_t tipo, uint32_t bytes, uint32_t mc)
{
    uint32_t base = mc & ~0xFFu;
    r63d_p(l, R63D_PKT3(R63D_IT_SURFACE_SYNC, 4));
    r63d_p(l, tipo);
    r63d_p(l, (mc - base + bytes + 255) >> 8);
    r63d_p(l, base >> 8);
    r63d_p(l, 10);
}
#define S4_CB0 ((1u << 25) | (1u << 6))
#define S4_DB  ((1u << 26) | (1u << 14))
#define S4_TC  (1u << 23)
#define S4_VC  (1u << 24)
#define S4_SH  (1u << 27)

void r6v4_sync(r6_lote_t *l, int tipo, uint32_t mc, uint32_t bytes)
{
    static const uint32_t t[5] = { S4_TC, S4_VC, S4_SH, S4_CB0, S4_DB };
    if (tipo >= 0 && tipo < 5 && bytes) sync4(l, t[tipo], bytes, mc);
}

/* Los dos sombreadores de un dibujo v4 y lo que el SPI necesita para unirlos. */
void r6v4_programas(r6_lote_t *l, const r6v4_cab_t *vs, uint32_t mc_vs, const r6v4_cab_t *fs, uint32_t mc_fs)
{
    r63d_reg(l, 0x28858, mc_vs >> 8);                                   /* SQ_PGM_START_VS */
    r63d_reg(l, 0x28868, vs->ngpr | (vs->pilha << 8));                  /* SQ_PGM_RESOURCES_VS: NUM_GPRS, STACK_SIZE */
    r63d_reg(l, 0x288D0, 0);                                            /* SQ_PGM_CF_OFFSET_VS */
    r63d_reg(l, 0x28840, mc_fs >> 8);                                   /* SQ_PGM_START_PS */
    r63d_reg(l, 0x28850, fs->ngpr | (fs->pilha << 8) | (1u << 28));     /* SQ_PGM_RESOURCES_PS (+ UNCACHED_FIRST_INST) */
    r63d_reg(l, 0x28854, 2);                                            /* SQ_PGM_EXPORTS_PS: un color */
    r63d_reg(l, 0x288CC, 0);                                            /* SQ_PGM_CF_OFFSET_PS */
    /* SPI: semántica de cada PARAM exportado (4 por registro) y de cada entrada del de fragmentos */
    uint32_t id[(R6V4_MAX_PARAM + 3) / 4];
    for (int i = 0; i < (R6V4_MAX_PARAM + 3) / 4; i++) id[i] = 0;
    for (uint32_t j = 0; j < vs->nparam; j++) id[j / 4] |= (uint32_t)vs->sem[j] << (8 * (j % 4));
    r63d_regs(l, 0x28614, id, (int)((vs->nparam + 3) / 4));             /* SPI_VS_OUT_ID_0.. */
    r63d_reg(l, 0x286C4, (vs->nparam - 1) << 1);                        /* SPI_VS_OUT_CONFIG: VS_EXPORT_COUNT */
    /* Como r600_update_ps_state de Mesa: todas las entradas cuentan en NUM_INTERP (la i en el GPR i), también
     * gl_FragCoord y gl_FrontFacing (semántica 0, plana), que el SPI escribe en su GPR (POSITION_ADDR, FRONT_FACE_ADDR). */
    uint32_t in[R6V4_MAX_PARAM];
    for (uint32_t i = 0; i < fs->nparam; i++) {
        bool plana = i == fs->pos_gpr || i == fs->face_gpr;
        in[i] = (plana ? 0u : fs->sem[i]) | (1u << 8) | (plana ? 1u << 10 : 0u);   /* SEMANTIC, DEFAULT_VAL (0, 0, 0, 1), FLAT_SHADE */
    }
    r63d_regs(l, 0x28644, in, (int)fs->nparam);                         /* SPI_PS_INPUT_CNTL_0.. */
    uint32_t c0 = fs->nparam | (1u << 28);                              /* NUM_INTERP, PERSP_GRADIENT_ENA */
    if (fs->pos_gpr != R6V4_NADA) c0 |= (1u << 8) | (fs->pos_gpr << 10) | (1u << 26);   /* POSITION_ENA, _ADDR, BARYC_SAMPLE_CNTL */
    uint32_t c1 = 0;
    if (fs->face_gpr != R6V4_NADA) c1 = (1u << 8) | (fs->face_gpr << 12);   /* FRONT_FACE_ENA, CHAN x, ADDR */
    uint32_t v[3] = { c0, c1, 0 };
    r63d_regs(l, 0x286CC, v, 3);                                        /* SPI_PS_IN_CONTROL_0, _1, SPI_INTERP_CONTROL_0 */
    r63d_reg(l, 0x286D8, fs->pos_gpr != R6V4_NADA ? 1u : 0u);           /* SPI_INPUT_Z: PROVIDE_Z_TO_SPI con gl_FragCoord */
    /* DB_SHADER_CONTROL: con discard, Z después del sombreador y KILL_ENABLE (Mesa, r600_update_db_shader_control) */
    bool kill = (fs->flags & R6V4_F_KILL) != 0;
    r63d_reg(l, 0x2880C, (kill ? (1u << 6) : (1u << 4)) | (1u << 9));
}

/* Un atributo: el búfer 160 + k del sombreador de vértices. */
void r6v4_atrib(r6_lote_t *l, int k, uint32_t mc, uint32_t bytes, uint32_t passo)
{
    uint32_t v[7] = { mc, bytes - 1u, passo << 8, 1, 0, 0, 3u << 30 };
    r63d_regs(l, 0x38000 + (160u + (uint32_t)k) * 28u, v, 7);
}

/* Una textura (2D o cubo) con sus niveles y su muestreador: recurso y muestreador «u» del banco (fragmentos 0..,
 * vértices 160 + 16 + u y 18 + u). */
void r6v4_textura(r6_lote_t *l, bool vs, int u, uint32_t mc, const r6v4_tex_t *t, bool cubo, const gpu3d_v4_amostra_t *a)
{
    static const uint32_t env[3] = { 0, 2, 1 };                  /* REPEAT -> WRAP, CLAMP -> CLAMP_LAST_TEXEL, MIRRORED -> MIRROR */
    uint32_t v[7];
    uint32_t niv = (uint32_t)t->niveis;
    if (a->min_mip == 0) niv = 1;
    v[0] = (cubo ? 3u : 1u) | (1u << 3) | ((t->passo[0] / 8u - 1u) << 8) | ((t->larg[0] - 1u) << 19);   /* DIM, LINEAR_ALIGNED */
    v[1] = (t->alt[0] - 1u) | (26u << 26);                       /* TEX_HEIGHT, TEX_DEPTH 0, FMT_8_8_8_8 */
    v[2] = mc >> 8;
    v[3] = (niv > 1 ? mc + t->off[1] : mc) >> 8;                 /* MIP_ADDRESS: el nivel 1 */
    v[4] = (1u << 14) | (2u << 16) | (1u << 19) | (0u << 22) | (3u << 25);   /* 0xAARRGGBB -> R, G, B, A */
    v[5] = (niv - 1u) | (cubo ? 5u << 17 : 0u);                  /* LAST_LEVEL, LAST_ARRAY (las 6 caras) */
    v[6] = 2u << 30;                                             /* textura válida */
    uint32_t r = vs ? 160u + (uint32_t)R6V4_RES_TEX_VS + (uint32_t)u : (uint32_t)u;
    r63d_regs(l, 0x38000 + r * 28u, v, 7);
    uint32_t ws = env[a->wrap_s > 2 ? 0 : a->wrap_s], wt = env[a->wrap_t > 2 ? 0 : a->wrap_t];
    if (cubo) ws = wt = 2;                                       /* cubos: siempre sujetos (CLAMP_TO_EDGE de GL) */
    uint32_t mip = a->min_mip > 2 ? 0 : a->min_mip;              /* NONE, POINT, LINEAR */
    v[0] = ws | (wt << 3) | (2u << 6) | ((a->mag_img ? 1u : 0u) << 9) | ((a->min_img ? 1u : 0u) << 12) | (mip << 17);
    v[1] = (15u << 6) << 10;                                     /* MIN_LOD 0, MAX_LOD 15 (en 4.6) */
    v[2] = 0;
    uint32_t s = vs ? 18u + (uint32_t)u : (uint32_t)u;
    r63d_regs(l, 0x3C000 + s * 12u, v, 3);
}

/* G3D4 (0 ZERO .. 14 SRC_ALPHA_SATURATE) -> V_028804_BLEND_*; ecuaciones -> COMB_*. */
static uint32_t fator4(uint32_t f)
{
    static const uint8_t m[15] = { 0, 1, 2, 3, 8, 9, 4, 5, 6, 7, 13, 14, 19, 20, 10 };
    return f < 15 ? m[f] : 1u;
}
static uint32_t eq4(uint32_t e) { return e == 1 ? 1u : e == 2 ? 4u : 0u; }
static uint32_t opest4(uint32_t o) { static const uint8_t m[8] = { 0, 1, 2, 3, 4, 6, 7, 5 }; return o < 8 ? m[o] : 0u; }

/* La multiplicación de un float (bits) por 2^k sin coma flotante (normales; 0 y lo demás sin tocar). */
static uint32_t f_pot2(uint32_t b, int k)
{
    uint32_t e = (b >> 23) & 0xFFu;
    if (!e || e == 0xFFu) return b;
    int ne = (int)e + k;
    if (ne <= 0) return b & 0x80000000u;
    if (ne >= 255) return (b & 0x80000000u) | 0x7F800000u;
    return (b & ~(0xFFu << 23)) | ((uint32_t)ne << 23);
}

/* El estado de fragmentos y del rasterizador de ES 2.0 de un dibujo (todo cada vez). zbits 0/16/24 del destino. */
void r6v4_estado(r6_lote_t *l, const gpu3d_v4_estado_t *e, int larg, int alt, int zbits, bool estencil, bool r600_puro, bool kill)
{
    uint32_t z = 0;
    if (e->z_on && zbits) z |= (1u << 1) | (e->z_escrita ? 1u << 2 : 0u) | ((e->z_func & 7u) << 4);
    if (e->est_on && estencil) {
        for (int f = 0; f < 2; f++) {
            const gpu3d_v4_est_t *s = &e->est[f];
            uint32_t v = (s->func & 7u) | (opest4(s->falha) << 3) | (opest4(s->zpassa) << 6) | (opest4(s->zfalha) << 9);
            z |= v << (f ? 20 : 8);
        }
        z |= 1u | (1u << 7);                                    /* STENCIL_ENABLE, BACKFACE_ENABLE */
    }
    r63d_reg(l, 0x28800, z);                                    /* DB_DEPTH_CONTROL */
    uint32_t rm[2];
    for (int f = 0; f < 2; f++)
        rm[f] = (e->est[f].ref & 0xFFu) | ((e->est[f].masc_v & 0xFFu) << 8) | ((e->est[f].masc_e & 0xFFu) << 16);
    r63d_regs(l, 0x28430, rm, 2);                               /* DB_STENCILREFMASK, _BF */
    r63d_reg(l, 0x28410, 0);                                    /* SX_ALPHA_TEST_CONTROL: no hay en ES 2.0 */
    (void)kill;
    r63d_reg(l, 0x28238, e->masc_cor & 0xFu);                   /* CB_TARGET_MASK */
    r63d_reg(l, 0x28808, (0xCCu << 16) | (e->mez_on ? (1u << 8) | (r600_puro ? 0u : 1u << 7) : 0u));   /* CB_COLOR_CONTROL */
    uint32_t b = fator4(e->src_rgb) | (eq4(e->eq_rgb) << 5) | (fator4(e->dst_rgb) << 8) |
                 (fator4(e->src_a) << 16) | (eq4(e->eq_a) << 21) | (fator4(e->dst_a) << 24) | (1u << 29);
    r63d_reg(l, 0x28804, b);                                    /* CB_BLEND_CONTROL (alfa separado siempre) */
    if (!r600_puro) r63d_reg(l, 0x28780, b);                    /* CB_BLEND0_CONTROL */
    r63d_regs(l, 0x28414, e->cor_mez, 4);                       /* CB_BLEND_RED..ALPHA */
    /* tijera (las coordenadas de GL ya son las de la tarjeta: la fila 0 es la de abajo en los dos) */
    int x0 = 0, y0 = 0, x1 = larg, y1 = alt;
    if (e->tij_on) { x0 = e->tij[0]; y0 = e->tij[1]; x1 = x0 + e->tij[2]; y1 = y0 + e->tij[3]; }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > larg) x1 = larg;
    if (y1 > alt) y1 = alt;
    if (x1 < x0) x1 = x0;
    if (y1 < y0) y1 = y0;
    uint32_t v[6];
    v[0] = (uint32_t)x0 | ((uint32_t)y0 << 16) | (1u << 31);
    v[1] = (uint32_t)x1 | ((uint32_t)y1 << 16);
    r63d_regs(l, 0x28240, v, 2);                                /* PA_SC_GENERIC_SCISSOR */
    /* rasterizador: recorte de GL, vista, w de verdad; caras y desplazamiento de polígonos */
    v[0] = 1u << 24;                                            /* PA_CL_CLIP_CNTL: DX_LINEAR_ATTR_CLIP_ENA (como v3) */
    uint32_t su = e->frente_ccw ? 0u : (1u << 2);               /* FACE: 0 = las de la izquierda (CCW) son las de frente */
    if (e->cull & 1u) su |= 1u;
    if (e->cull & 2u) su |= 2u;
    if (e->off_on) su |= (1u << 11) | (1u << 12);               /* POLY_OFFSET_FRONT_ENABLE, BACK */
    v[1] = su;
    v[2] = 0x3Fu | (1u << 10);                                  /* PA_CL_VTE_CNTL: las seis de la vista, w de verdad */
    r63d_regs(l, 0x28810, v, 3);
    /* vista: escala w/2 y desplazamiento x + w/2 (en bits de float, sin coma flotante) */
    v[0] = f_pot2(r63d_float(e->vp[2]), -1);
    v[1] = f_pot2(r63d_float(2 * e->vp[0] + e->vp[2]), -1);
    v[2] = f_pot2(r63d_float(e->vp[3]), -1);
    v[3] = f_pot2(r63d_float(2 * e->vp[1] + e->vp[3]), -1);
    v[4] = e->z_escala;
    v[5] = e->z_trasl;
    r63d_regs(l, 0x2843C, v, 6);                                /* PA_CL_VPORT_XSCALE_0 .. ZOFFSET_0 */
    /* desplazamiento de polígonos (r600_emit_polygon_offset de Mesa): escala * 16; unidades * 2 con Z de 24, * 4 con 16 */
    v[0] = zbits == 16 ? (uint32_t)(uint8_t)(-16) : (uint32_t)(uint8_t)(-24);   /* POLY_OFFSET_NEG_NUM_DB_BITS */
    v[1] = 0;
    v[2] = e->off_on ? f_pot2(e->off_fator, 4) : 0u;
    v[3] = e->off_on ? f_pot2(e->off_unid, zbits == 16 ? 2 : 1) : 0u;
    v[4] = v[2]; v[5] = v[3];
    r63d_regs(l, 0x28DF8, v, 6);                                /* PA_SU_POLY_OFFSET_DB_FMT_CNTL .. BACK_OFFSET */
}

/* El dibujo: «n» vértices (sin índices) o «n» índices de 16 o 32 bits desde mc_idx. prim: G3D4_PRIM_*. */
void r6v4_desenhar(r6_lote_t *l, uint32_t prim, uint32_t n, uint32_t tipo_ind, uint32_t mc_idx)
{
    uint32_t t = prim == G3D4_PRIM_TIRA ? 6u : prim == G3D4_PRIM_LEQUE ? 5u : 4u;   /* DI_PT_TRISTRIP, TRIFAN, TRILIST */
    r63d_reg(l, 0x8958, t);                                     /* VGT_PRIMITIVE_TYPE */
    r63d_p(l, R63D_PKT3(R63D_IT_INDEX_TYPE, 1));
    r63d_p(l, tipo_ind == 4 ? 1u : 0u);                         /* VGT_INDEX_32 o _16 */
    r63d_p(l, R63D_PKT3(R63D_IT_NUM_INSTANCES, 1));
    r63d_p(l, 1);
    if (tipo_ind) {
        r63d_p(l, R63D_PKT3(R63D_IT_DRAW_INDEX, 4));
        r63d_p(l, mc_idx);
        r63d_p(l, 0);
        r63d_p(l, n);
        r63d_p(l, 0);                                           /* DI_SRC_SEL_DMA */
    } else {
        r63d_p(l, R63D_PKT3(R63D_IT_DRAW_INDEX_AUTO, 2));
        r63d_p(l, n);
        r63d_p(l, 2);                                           /* DI_SRC_SEL_AUTO_INDEX */
    }
}

/* El programa de limpiar del driver (D491): vértices ya en la pantalla (x, y, z, 1) desde el búfer 0 a POS0 (y un
 * PARAM de relleno), y el color constante 0 de fragmentos. Devuelven palabras; las cabeceras se rellenan con lo justo. */
int r6v4_limpar_vs(uint32_t *p, r6v4_cab_t *c, bool r7)
{
    for (int i = 0; i < 16; i++) p[i] = 0;
    p[0] = 4; p[1] = (0u << 10) | (2u << 23) | (1u << 31);                          /* VTX: 1 lectura en la palabra 8 (64 bits 4) */
    p[2] = 60u | (1u << 13) | (1u << 15); p[3] = 0u | (1u << 3) | (2u << 6) | (3u << 9) | (0x28u << 23) | (1u << 31);   /* POS0 = R1 */
    p[4] = 0u | (2u << 13) | (1u << 15); p[5] = 0u | (1u << 3) | (2u << 6) | (3u << 9) | (1u << 21) | (0x28u << 23) | (1u << 31);   /* PARAM0 = R1; fin */
    p[6] = p[7] = 0;
    p[8] = (0u << 8) | (0u << 16) | (31u << 26);                                    /* recurso 160, índice R0.x */
    p[9] = 1u | (0u << 9) | (1u << 12) | (2u << 15) | (3u << 18) | (0x23u << 22) | (2u << 28) | (1u << 30);
    p[10] = 1u << 19; p[11] = 0;
    for (unsigned i = 0; i < sizeof *c; i++) ((uint8_t *)c)[i] = 0;
    c->magia = R6V4_MAGIA; c->versao = R6V4_VERSAO; c->tipo = 0; c->flags = r7 ? R6V4_F_R7 : 0;
    c->npal = 12; c->ngpr = 2; c->natrib = 1; c->nparam = 1; c->sem[0] = R6V4_SEM_RELLENO;
    c->pos_gpr = c->face_gpr = R6V4_NADA;
    for (int k = 0; k < R6V4_MAX_ATRIB; k++) c->vtx_pal[k] = 0xFFFF;
    c->vtx_pal[0] = 8;
    return 12;
}
int r6v4_limpar_fs(uint32_t *p, r6v4_cab_t *c, bool r7)
{
    for (int i = 0; i < 16; i++) p[i] = 0;
    p[0] = 2; p[1] = (3u << 18) | (8u << 26) | (1u << 31);                          /* ALU: 4 ranuras en la palabra 4 (64 bits 2) */
    p[2] = 0u | (0u << 13) | (1u << 15); p[3] = 0u | (1u << 3) | (2u << 6) | (3u << 9) | (1u << 21) | (0x28u << 23) | (1u << 31);   /* PIXEL0 = R1; fin */
    for (uint32_t ch = 0; ch < 4; ch++) {                                           /* R1.c = C0.c (constante 0 de fragmentos) */
        p[4 + 2 * ch] = 256u | (ch << 10) | (ch == 3 ? 1u << 31 : 0u);
        p[5 + 2 * ch] = (1u << 4) | (0x19u << (r7 ? 7 : 8)) | (1u << 21) | (ch << 29);
    }
    for (unsigned i = 0; i < sizeof *c; i++) ((uint8_t *)c)[i] = 0;
    c->magia = R6V4_MAGIA; c->versao = R6V4_VERSAO; c->tipo = 1; c->flags = r7 ? R6V4_F_R7 : 0;
    c->npal = 12; c->ngpr = 2; c->nparam = 1; c->sem[0] = R6V4_SEM_RELLENO; c->nuni = 1;
    c->pos_gpr = c->face_gpr = R6V4_NADA;
    for (int k = 0; k < R6V4_MAX_ATRIB; k++) c->vtx_pal[k] = 0xFFFF;
    return 12;
}

/* Al volver de v4 a v1/v2/v3: el rasterizador del estado base (sin recorte, vértices en la pantalla, sin caras), sin
 * desplazamiento de polígonos, el SPI sin gl_FragCoord ni gl_FrontFacing y el DB_SHADER_CONTROL del estado base. Lo
 * demás (programas, SPI de v1/v2, Z, mezcla, máscaras, tijera) lo vuelve a poner el modo que entra. */
void r6v4_sair(r6_lote_t *l)
{
    uint32_t v[6] = { 1u << 16, 1u << 2, (1u << 8) | (1u << 9), 0, 0, 0 };
    r63d_regs(l, 0x28810, v, 3);                                /* PA_CL_CLIP_CNTL, PA_SU_SC_MODE_CNTL, PA_CL_VTE_CNTL */
    v[0] = v[1] = v[2] = 0;
    r63d_regs(l, 0x28DF8, v, 6);                                /* desplazamiento de polígonos */
    r63d_reg(l, 0x286D0, 0);                                    /* SPI_PS_IN_CONTROL_1 */
    r63d_reg(l, 0x286D8, 0);                                    /* SPI_INPUT_Z */
    r63d_reg(l, 0x2880C, (1u << 4) | (1u << 9));                /* DB_SHADER_CONTROL del estado base */
    r63d_regs(l, 0x28414, v, 4);                                /* CB_BLEND_RED..ALPHA */
}

/* El estado de una limpieza de v4: un rectángulo en coordenadas de la pantalla (como los dibujos de v1), el color con
 * su máscara (mc 0: no), el Z siempre (con escritura si z), el esténcil REPLACE con «est» si se pide. */
void r6v4_estado_limpar(r6_lote_t *l, int larg, int alt, bool cor, bool z, bool est, uint32_t ref)
{
    uint32_t d = 0;
    if (z || est) d = (1u << 1) | (z ? 1u << 2 : 0u) | (7u << 4);
    if (est) {
        uint32_t s = 7u | (2u << 3) | (2u << 6) | (2u << 9);    /* ALWAYS; REPLACE en los tres casos */
        d |= 1u | (1u << 7) | (s << 8) | (s << 20);
    }
    r63d_reg(l, 0x28800, d);                                    /* DB_DEPTH_CONTROL */
    uint32_t rm[2] = { (ref & 0xFFu) | (0xFFu << 8) | (0xFFu << 16), (ref & 0xFFu) | (0xFFu << 8) | (0xFFu << 16) };
    r63d_regs(l, 0x28430, rm, 2);
    r63d_reg(l, 0x28410, 0);
    r63d_reg(l, 0x2880C, (1u << 4) | (1u << 9));
    r63d_reg(l, 0x28238, cor ? 0xFu : 0u);                      /* CB_TARGET_MASK */
    r63d_reg(l, 0x28808, 0xCCu << 16);                          /* sin mezcla */
    uint32_t v[3];
    v[0] = 1u << 31;
    v[1] = (uint32_t)larg | ((uint32_t)alt << 16);
    r63d_regs(l, 0x28240, v, 2);                                /* PA_SC_GENERIC_SCISSOR: todo el destino */
    v[0] = 1u << 16; v[1] = 1u << 2; v[2] = (1u << 8) | (1u << 9);
    r63d_regs(l, 0x28810, v, 3);                                /* sin recorte, sin caras, vértices en la pantalla */
}

/* Los 32 bits de un double (z de glClearDepthf, de 0 a 1) como float, redondeando al más próximo. */
uint32_t r6v4_f_de_double(uint32_t lo, uint32_t hi)
{
    uint32_t s = hi & 0x80000000u;
    int e = (int)((hi >> 20) & 0x7FFu);
    if (!e) return s;                                           /* 0 (y los subnormales de double, que no caben) */
    if (e == 0x7FF) return s | 0x7F800000u | ((hi & 0xFFFFFu) || lo ? 0x400000u : 0u);
    int fe = e - 1023 + 127;
    if (fe >= 255) return s | 0x7F800000u;
    if (fe <= 0) return s;
    uint32_t m = ((hi & 0xFFFFFu) << 3) | (lo >> 29), resto = lo & 0x1FFFFFFFu;
    uint32_t r = ((uint32_t)fe << 23) | m;
    if (resto > 0x10000000u || (resto == 0x10000000u && (m & 1u))) r++;
    return s | r;
}
