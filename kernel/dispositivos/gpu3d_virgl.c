// SPDX-License-Identifier: GPL-3.0-only
/* gpu3d_virgl.c - el 3D de gpu3d por VirGL (D474): la GPU del anfitrión en QEMU y Proxmox.
 *
 * Con una virtio-gpu que negoció VIRGL (D472, D473) la capa gpu3d (kernel/gui/gpu3d.c) elige este driver y lo
 * somete a su autoprueba de siempre (las ocho pruebas contra lo que debe salir, píxel a píxel). Todo va por el
 * contexto 3D número 2 de virglrenderer, con el codificador de virgl.c:
 *   - destino: un recurso 2D B8G8R8A8 con respaldo en RAM (para leerlo con TRANSFER_FROM_HOST_3D) y un Z sin
 *     respaldo (Z24_UNORM_S8_UINT o Z16_UNORM), cada uno con su objeto «surface», en el framebuffer;
 *   - vértices: los gpu3d_vert_t tal cual (32 bytes) se escriben dentro del mismo SUBMIT_3D que los dibuja
 *     (RESOURCE_INLINE_WRITE) en un búfer de vértices de 1 MB que se recorre en anillo: una sola ida y vuelta
 *     por la cola en cada entrega;
 *   - sombreadores TGSI en texto: el de vértices pasa de píxeles a coordenadas de recorte (con w = 1/rhw, así la
 *     GPU interpola con perspectiva) con dos constantes que cambian con el destino; dos de fragmentos (color y
 *     color por textura), los dos con el especular sumado al final;
 *   - estado: mezcla, Z y muestreo se crean la primera vez que hacen falta y se guardan (cada combinación de v1
 *     es un objeto; nunca se destruyen hasta soltar el contexto);
 *   - texturas: un recurso 2D B8G8R8A8 por hueco (0xAARRGGBB en memoria, sin conversión) con su «sampler view»;
 *   - vallas: los dibujos van sin valla (QEMU responde al encolarlos); esperar manda un NOP con valla, cuya
 *     respuesta llega cuando la GPU terminó todo lo anterior; leer va con valla;
 *   - presentar (D432): el cuadro vuelve a la RAM (TRANSFER_FROM_HOST_3D del rectángulo) y la CPU lo escala al
 *     respaldo del escritorio, que va al scanout por vg_atualizar/vg_descargar. Es lo sencillo y robusto: la
 *     pantalla y su respaldo nunca se separan (el cursor y la vuelta al compositor leen ese respaldo).
 * Solo gpu3d v1 (y presentar): lo que no cabe lo dibuja SaguiGL por software. El kernel no usa coma flotante:
 * los reales que hacen falta se construyen con enteros. */
#include "vigia.h"
#include "gpu3d.h"
#include "virgl.h"
#include "virtio_gpu.h"
#include "console.h"
#include "memoria.h"
#include "sensores_conv.h"
#include "texto.h"
#include "video.h"

#define CTX          2u
#define SUB_PAG      40u                    /* el búfer de SUBMIT_3D: 160 KB (3072 vértices son 96 KB) */
#define VB_BYTES     (1u << 20)
#define MAX_LADO     2048
#define PRAZO_ORDEN  500u
#define F_1          0x3F800000u
#define F_M1         0xBF800000u
#define F_2          0x40000000u
#define F_05         0x3F000000u
#define PIPE_CLEAR_DEPTH   (1u << 0)
#define PIPE_CLEAR_STENCIL (1u << 1)
#define PIPE_CLEAR_COLOR0  (1u << 2)
#define PIPE_PRIM_TRIANGLES 4
#define BF_ONE        1u
#define BF_SRC_ALPHA  3u
#define BF_ZERO       0x11u
#define BF_INV_SRC_ALPHA 0x13u

typedef struct { uint32_t id; uint8_t *resp; uint32_t pg; int l, a; uint32_t vista; } tex_t;

static bool pronto;
static uint8_t *sub;                         /* SUB_PAG páginas: cabecera + flujo */
static virgl_flujo_t fl;
static uint32_t prox_id = 0x100, prox_h;     /* id de recurso (del dispositivo) y asa de objeto (del contexto) */
static uint32_t vb_id, vb_desl;
static uint32_t rt_id, z_id, rt_surf, z_surf, rt_pg;
static uint8_t *rt_resp;
static int L, A, zb;
static tex_t tex[GPU3D_TEXTURAS];
static uint32_t h_rast, h_ve, h_vs, h_fs_cor, h_fs_tex;
static uint32_t h_blend[17], h_dsa[16], h_samp[8];
static g3d_vala_t enviada, feita;
static uint32_t fmt_z24, fmt_z16;           /* los formatos de Z que el anfitrión sabe usar (capset) */
static uint32_t n_envios, n_bytes_vert, usado_kb;
static uint32_t fmt_zs;   /* D480: Z24S8 o S8Z24 si el anfitrion lo tiene (0: sin estencil) */
static void v4_zerar(void);
static void v4_soltar_tudo(void);

/* ------------------------------------------------------------ números reales con enteros */

/* num/den (enteros, den > 0) en IEEE 754 de 32 bits, redondeado. */
static uint32_t fl_div(uint32_t num, uint32_t den)
{
    if (!num || !den) return 0;
    uint64_t n = num, d = den;
    int k = 0;
    while (n < (d << 23)) { n <<= 1; k++; }
    while (n >= (d << 24)) { d <<= 1; k--; }
    uint32_t q = (uint32_t)sconv_div64(n + d / 2, (uint32_t)d);
    if (q >= (1u << 24)) { q >>= 1; k--; }
    return ((uint32_t)(127 + 23 - k) << 23) | (q & 0x7FFFFFu);
}

/* ------------------------------------------------------------ el flujo */

static void iniciar_flujo(void)
{
    fl.p = (uint32_t *)(sub + VIRGL_CAB_ENVIAR);
    fl.n = 0;
    fl.max = (SUB_PAG * PAGINA - VIRGL_CAB_ENVIAR) / 4;
    fl.lleno = false;
}

static int enviar(bool valla, uint32_t ms)
{
    if (fl.lleno) { klog("[GPU3D] virgl: el flujo no cabe en el bufer de SUBMIT_3D\n"); return G3D_FALHA; }
    if (!fl.n) return G3D_OK;
    uint32_t t = virgl_enviar(CTX, sub, fl.n, valla, ms);
    n_envios++;
    iniciar_flujo();
    if (t != 0x1100u) { klog("[GPU3D] virgl: SUBMIT_3D respondio %x\n", t); return G3D_FALHA; }
    enviada++;
    if (valla) feita = enviada;
    return G3D_OK;
}

static uint32_t asa(void) { return ++prox_h; }
static void cmd(uint32_t c, uint32_t obj, uint32_t len) { virgl_cmd(&fl, c, obj, len); }
static void w(uint32_t v) { virgl_w(&fl, v); }
static void asociar(uint32_t obj, uint32_t h) { cmd(VC_ASOCIAR_OBJETO, obj, 1); w(h); }
static void destruir(uint32_t obj, uint32_t h) { if (h) { cmd(VC_DESTRUIR_OBJETO, obj, 1); w(h); } }

static uint8_t *pedir(uint32_t bytes, uint32_t *pg)
{
    uint32_t n = (bytes + PAGINA - 1) / PAGINA, f = memfisica_alocar_seguidas(n);
    if (!f) return NULL;
    memset((void *)f, 0, n * PAGINA);
    *pg = n;
    usado_kb += n * (PAGINA / 1024);
    return (uint8_t *)f;
}
static void devolver(uint8_t **p, uint32_t *pg)
{
    if (*p) { memfisica_liberar_seguidas((uint32_t)*p, *pg); usado_kb -= *pg * (PAGINA / 1024); }
    *p = NULL; *pg = 0;
}

/* ------------------------------------------------------------ sombreadores */

static const char vs_txt[] =
    "VERT\n"
    "DCL IN[0]\n"
    "DCL IN[1]\n"
    "DCL IN[2]\n"
    "DCL IN[3]\n"
    "DCL OUT[0], POSITION\n"
    "DCL OUT[1], GENERIC[0]\n"
    "DCL OUT[2], GENERIC[1]\n"
    "DCL OUT[3], GENERIC[2]\n"
    "DCL CONST[0..1]\n"
    "DCL TEMP[0..1]\n"
    "  0: RCP TEMP[0].x, IN[0].wwww\n"
    "  1: MAD TEMP[1], IN[0], CONST[0], CONST[1]\n"
    "  2: MUL OUT[0].xyz, TEMP[1], TEMP[0].xxxx\n"
    "  3: MOV OUT[0].w, TEMP[0].xxxx\n"
    "  4: MOV OUT[1], IN[1].zyxw\n"
    "  5: MOV OUT[2], IN[2].zyxw\n"
    "  6: MOV OUT[3], IN[3]\n"
    "  7: END\n";
static const char fs_cor_txt[] =
    "FRAG\n"
    "PROPERTY FS_COLOR0_WRITES_ALL_CBUFS 1\n"
    "DCL IN[0], GENERIC[0], PERSPECTIVE\n"
    "DCL IN[1], GENERIC[1], PERSPECTIVE\n"
    "DCL OUT[0], COLOR\n"
    "  0: ADD OUT[0].xyz, IN[0], IN[1]\n"
    "  1: MOV OUT[0].w, IN[0]\n"
    "  2: END\n";
static const char fs_tex_txt[] =
    "FRAG\n"
    "PROPERTY FS_COLOR0_WRITES_ALL_CBUFS 1\n"
    "DCL IN[0], GENERIC[0], PERSPECTIVE\n"
    "DCL IN[1], GENERIC[1], PERSPECTIVE\n"
    "DCL IN[2], GENERIC[2], PERSPECTIVE\n"
    "DCL OUT[0], COLOR\n"
    "DCL SAMP[0]\n"
    "DCL SVIEW[0], 2D, FLOAT\n"
    "DCL TEMP[0]\n"
    "  0: TEX TEMP[0], IN[2], SAMP[0], 2D\n"
    "  1: MUL TEMP[0], TEMP[0], IN[0]\n"
    "  2: ADD OUT[0].xyz, TEMP[0], IN[1]\n"
    "  3: MOV OUT[0].w, TEMP[0]\n"
    "  4: END\n";

/* ------------------------------------------------------------ objetos de estado (en caché) */

static uint32_t fator(uint8_t f)
{
    return f == G3D_F_ZERO ? BF_ZERO : f == G3D_F_ALFA ? BF_SRC_ALPHA : f == G3D_F_UM_MENOS_ALFA ? BF_INV_SRC_ALPHA : BF_ONE;
}

static uint32_t blend(const gpu3d_estado_t *e)
{
    bool mez = (e->flags & G3D_MEZCLA) != 0;
    int k = mez ? 1 + (e->mez_orig & 3) * 4 + (e->mez_dest & 3) : 0;
    if (h_blend[k]) return h_blend[k];
    uint32_t h = asa(), rt = 0xFu << 27;
    if (mez) {
        uint32_t o = fator(e->mez_orig), d = fator(e->mez_dest);
        rt |= 1u | (o << 4) | (d << 9) | (o << 17) | (d << 22);   /* suma en el color y en el alfa */
    }
    cmd(VC_CREAR_OBJETO, VO_BLEND, 11);
    w(h); w(0); w(0); w(rt);
    for (int i = 1; i < 8; i++) w(0);
    return h_blend[k] = h;
}

static uint32_t dsa(const gpu3d_estado_t *e)
{
    bool t = (e->flags & G3D_Z_TESTE) != 0, es = t && (e->flags & G3D_Z_ESCRITA);
    uint32_t f = e->func_z == G3D_Z_MENOR ? 1u : e->func_z == G3D_Z_MENOR_IGUAL ? 3u : 7u;   /* LESS, LEQUAL, ALWAYS */
    int k = (t ? 1 : 0) | (es ? 2 : 0) | (int)(t ? (e->func_z > 2 ? 2 : e->func_z) : 0) << 2;
    if (h_dsa[k]) return h_dsa[k];
    uint32_t h = asa();
    cmd(VC_CREAR_OBJETO, VO_DSA, 5);
    w(h); w(t ? (1u | (es ? 2u : 0u) | (f << 2)) : 0u); w(0); w(0); w(0);
    return h_dsa[k] = h;
}

static uint32_t amostrador(uint32_t flags)
{
    int k = (flags & G3D_TEX_REPETE_S ? 1 : 0) | (flags & G3D_TEX_REPETE_T ? 2 : 0) | (flags & G3D_TEX_LINEAR ? 4 : 0);
    if (h_samp[k]) return h_samp[k];
    uint32_t h = asa(), ws = k & 1 ? 0u : 2u, wt = k & 2 ? 0u : 2u, fi = k & 4 ? 1u : 0u;   /* REPEAT o CLAMP_TO_EDGE */
    cmd(VC_CREAR_OBJETO, VO_SAMPLER_STATE, 9);
    w(h);
    w(ws | (wt << 3) | (2u << 6) | (fi << 9) | (2u << 11) | (fi << 13));   /* sin mipmaps */
    for (int i = 0; i < 7; i++) w(0);                                      /* lod_bias, min_lod, max_lod, borde */
    return h_samp[k] = h;
}

/* ------------------------------------------------------------ el driver */

static void soltar_tex(int i)
{
    if (!tex[i].id) return;
    destruir(VO_SAMPLER_VIEW, tex[i].vista);
    enviar(false, PRAZO_ORDEN);
    virgl_recurso_soltar(tex[i].id);
    devolver(&tex[i].resp, &tex[i].pg);
    memset(&tex[i], 0, sizeof tex[i]);
}

static void soltar_alvo(void)
{
    if (rt_id) virgl_recurso_soltar(rt_id);
    if (z_id) virgl_recurso_soltar(z_id);
    devolver(&rt_resp, &rt_pg);
    rt_id = z_id = 0; L = A = 0;
}

static void v_desligar(void)
{
    if (!pronto) return;
    pronto = false;
    if (!virgl_ultima() || !vg_ativo()) {
        /* La GPU virtual dejó de responder: no se le manda nada más (cada orden esperaría su plazo) y los
         * respaldos se abandonan sin devolverlos, porque el anfitrión aún podría escribir en ellos. */
        klog("[GPU3D] virgl: la GPU virtual no responde; se abandonan el contexto y %u KB de respaldos\n", usado_kb);
        memset(tex, 0, sizeof tex);
        rt_id = z_id = vb_id = 0; rt_resp = NULL; rt_pg = 0; rt_surf = z_surf = 0; L = A = 0;
        sub = NULL; usado_kb = 0;
        v4_zerar();
        return;
    }
    v4_soltar_tudo();
    virgl_ctx_destruir(CTX);                         /* se lleva todos los objetos del contexto */
    for (int i = 0; i < GPU3D_TEXTURAS; i++) {
        if (tex[i].id) virgl_recurso_soltar(tex[i].id);
        devolver(&tex[i].resp, &tex[i].pg);
        memset(&tex[i], 0, sizeof tex[i]);
    }
    soltar_alvo();
    rt_surf = z_surf = 0;
    if (vb_id) virgl_recurso_soltar(vb_id);
    vb_id = 0;
    if (sub) memfisica_liberar_seguidas((uint32_t)sub, SUB_PAG);
    sub = NULL;
    usado_kb = 0;
}

static int v_iniciar(const pci_disp_t *d, int geracao, const acel_tela_t *t, uint32_t variante, char *m, int nm)
{
    (void)d; (void)geracao; (void)t; (void)variante;
    v_desligar();
    if (!virgl_disponible()) { snformatar(m, (size_t)nm, "la virtio-gpu no tiene VIRGL negociado"); return G3D_NAO; }
    uint32_t f = memfisica_alocar_seguidas(SUB_PAG);
    if (!f) { snformatar(m, (size_t)nm, "sin memoria para el bufer de ordenes"); return G3D_NAO; }
    sub = (uint8_t *)f;
    usado_kb = SUB_PAG * (PAGINA / 1024);
    iniciar_flujo();
    /* Los formatos que hacen falta, según el capset v1 del anfitrión. virglrenderer solo rellena las máscaras de
     * muestreo y de destino (las de profundidad y vértices llegan a cero), así que el Z se elige por la de muestreo:
     * con WSLg (Mesa d3d12) no hay Z24_UNORM_S8_UINT pero sí Z24X8. */
    uint32_t caps[65];
    if (!virgl_caps(caps, 65)) { memfisica_liberar_seguidas(f, SUB_PAG); sub = NULL; snformatar(m, (size_t)nm, "GET_CAPSET no respondio"); return G3D_FALHA; }
    #define TEM(k, fmt) ((caps[(k) + (fmt) / 32] >> ((fmt) % 32)) & 1u)
    static const uint32_t z24[] = { VFMT_Z24S8, VFMT_Z24X8, VFMT_S8Z24, VFMT_Z32F, VFMT_Z16 };
    fmt_z24 = fmt_z16 = 0;
    for (int i = 0; i < 5 && !fmt_z24; i++) if (TEM(VCAPS_MUESTREO, z24[i])) fmt_z24 = z24[i];
    fmt_z16 = TEM(VCAPS_MUESTREO, VFMT_Z16) ? VFMT_Z16 : fmt_z24;
    fmt_zs = TEM(VCAPS_MUESTREO, VFMT_Z24S8) ? VFMT_Z24S8 : TEM(VCAPS_MUESTREO, VFMT_S8Z24) ? VFMT_S8Z24 : 0;   /* D480: esténcil de v4 */
    klog("[GPU3D] virgl: formatos del anfitrion: muestreo %x %x %x, destino %x %x %x, Z %x, vertices %x %x %x; Z de 24 bits con el formato %u, de 16 con el %u\n",
         caps[1], caps[2], caps[3], caps[17], caps[18], caps[19], caps[33], caps[49], caps[50], caps[51], fmt_z24, fmt_z16);
    if (!fmt_z24 || !TEM(VCAPS_DESTINO, VFMT_B8G8R8A8) || !TEM(VCAPS_MUESTREO, VFMT_B8G8R8A8)) {
        memfisica_liberar_seguidas(f, SUB_PAG); sub = NULL;
        snformatar(m, (size_t)nm, "el anfitrion no tiene los formatos que hacen falta (B8G8R8A8 y un Z)");
        return G3D_NAO;
    }
    #undef TEM
    prox_h = 0; enviada = feita = 0; vb_desl = 0;
    memset(h_blend, 0, sizeof h_blend); memset(h_dsa, 0, sizeof h_dsa); memset(h_samp, 0, sizeof h_samp);
    memset(tex, 0, sizeof tex);
    if (!virgl_ctx_crear(CTX, "sagui-gpu3d")) {
        memfisica_liberar_seguidas(f, SUB_PAG); sub = NULL;
        snformatar(m, (size_t)nm, "CTX_CREATE no respondio");
        return G3D_FALHA;
    }
    pronto = true;
    vb_id = prox_id++;
    if (!virgl_recurso_crear(CTX, vb_id, TGT_BUFFER, FMT_BUFFER, BIND_VERTEX_BUFFER, VB_BYTES, 1, NULL, 0)) {
        vb_id = 0;
        v_desligar();
        snformatar(m, (size_t)nm, "no se pudo crear el bufer de vertices");
        return G3D_FALHA;
    }
    /* Estado fijo: rasterizador (sin recorte por Z: SaguiGL ya recortó; centros de píxel en .5), elementos de
     * vértice (posición, color, especular, u y v) y los tres sombreadores. */
    h_rast = asa();
    cmd(VC_CREAR_OBJETO, VO_RASTERIZER, 9);
    w(h_rast); w((1u << 29) | (1u << 30)); w(F_1); w(0); w(0); w(F_1); w(0); w(0); w(0);
    asociar(VO_RASTERIZER, h_rast);
    h_ve = asa();
    cmd(VC_CREAR_OBJETO, VO_VERTEX_ELEMENTS, 1 + 4 * 4);
    w(h_ve);
    w(0);  w(0); w(0); w(VFMT_R32G32B32A32_F);   /* x, y, z, rhw */
    w(16); w(0); w(0); w(VFMT_R8G8B8A8);         /* cor: bytes B, G, R, A (el sombreador los ordena) */
    w(20); w(0); w(0); w(VFMT_R8G8B8A8);         /* espec */
    w(24); w(0); w(0); w(VFMT_R32G32_F);         /* u, v */
    asociar(VO_VERTEX_ELEMENTS, h_ve);
    h_vs = asa(); virgl_sombreador(&fl, h_vs, VSOMBRA_VERTICES, vs_txt);
    h_fs_cor = asa(); virgl_sombreador(&fl, h_fs_cor, VSOMBRA_FRAGMENTOS, fs_cor_txt);
    h_fs_tex = asa(); virgl_sombreador(&fl, h_fs_tex, VSOMBRA_FRAGMENTOS, fs_tex_txt);
    cmd(VC_ASOCIAR_SOMBR, 0, 2); w(h_vs); w(VSOMBRA_VERTICES);
    cmd(VC_ASOCIAR_SOMBR, 0, 2); w(h_fs_cor); w(VSOMBRA_FRAGMENTOS);
    if (enviar(true, GPU3D_PRAZO_MS) != G3D_OK) {
        v_desligar();
        snformatar(m, (size_t)nm, "el estado fijo no se pudo enviar");
        return G3D_FALHA;
    }
    klog("[GPU3D] virgl: contexto %u con el estado fijo y tres sombreadores TGSI; bufer de vertices de %u KB\n", CTX, VB_BYTES >> 10);
    return G3D_OK;
}

static int v_alvo(int larg, int alt, int zbits)
{
    if (!pronto) return G3D_FALHA;
    if (larg < 8 || alt < 8 || larg > MAX_LADO || alt > MAX_LADO) return G3D_NAO;
    uint32_t pg = 0;
    uint8_t *r = pedir((uint32_t)(larg * alt) * 4, &pg);
    if (!r) return G3D_NAO;
    uint32_t nrt = prox_id++, nz = prox_id++;
    int nzb = zbits == 16 ? 16 : 24;
    uint32_t zf = nzb == 16 ? fmt_z16 : fmt_z24;
    if (!virgl_recurso_crear(CTX, nrt, TGT_2D, VFMT_B8G8R8A8, BIND_RENDER_TARGET | BIND_SAMPLER_VIEW, (uint32_t)larg, (uint32_t)alt,
                             r, (uint32_t)(larg * alt) * 4)) { devolver(&r, &pg); return G3D_FALHA; }
    if (!virgl_recurso_crear(CTX, nz, TGT_2D, zf, BIND_DEPTH_STENCIL, (uint32_t)larg, (uint32_t)alt, NULL, 0)) {
        virgl_recurso_soltar(nrt); devolver(&r, &pg); return G3D_FALHA;
    }
    uint32_t sc = asa(), sz = asa();
    cmd(VC_CREAR_OBJETO, VO_SURFACE, 5); w(sc); w(nrt); w(VFMT_B8G8R8A8); w(0); w(0);
    cmd(VC_CREAR_OBJETO, VO_SURFACE, 5); w(sz); w(nz); w(zf); w(0); w(0);
    cmd(VC_SET_FRAMEBUFFER, 0, 3); w(1); w(sz); w(sc);
    destruir(VO_SURFACE, rt_surf);
    destruir(VO_SURFACE, z_surf);
    /* Ventana: de [-1, 1] a píxeles, sin invertir (la fila 0 del recurso es la de arriba, y = 0). */
    cmd(VC_SET_VIEWPORT, 0, 7); w(0);
    w(g3d_float_de_fixo(larg, 1)); w(g3d_float_de_fixo(alt, 1)); w(F_05);
    w(g3d_float_de_fixo(larg, 1)); w(g3d_float_de_fixo(alt, 1)); w(F_05);
    /* Constantes del sombreador de vértices: CONST[0] = (2/L, 2/A, 2, 0), CONST[1] = (-1, -1, -1, 0). */
    cmd(VC_CONSTANTES, 0, 2 + 8); w(VSOMBRA_VERTICES); w(0);
    w(fl_div(2, (uint32_t)larg)); w(fl_div(2, (uint32_t)alt)); w(F_2); w(0);
    w(F_M1); w(F_M1); w(F_M1); w(0);
    if (enviar(false, PRAZO_ORDEN) != G3D_OK) { virgl_recurso_soltar(nrt); virgl_recurso_soltar(nz); devolver(&r, &pg); return G3D_FALHA; }
    soltar_alvo();
    rt_id = nrt; z_id = nz; rt_surf = sc; z_surf = sz; rt_resp = r; rt_pg = pg;
    L = larg; A = alt; zb = nzb;
    return G3D_OK;
}

static int v_limpar(uint32_t mascara, uint32_t c)
{
    if (!pronto || !rt_id) return G3D_FALHA;
    uint32_t b = (mascara & 1 ? PIPE_CLEAR_COLOR0 : 0) | (mascara & 2 ? PIPE_CLEAR_DEPTH | PIPE_CLEAR_STENCIL : 0);
    if (!b) return G3D_OK;
    cmd(VC_LIMPIAR, 0, 8);
    w(b);
    w(fl_div((c >> 16) & 0xFF, 255)); w(fl_div((c >> 8) & 0xFF, 255)); w(fl_div(c & 0xFF, 255)); w(0);
    w(0); w(0x3FF00000u);                  /* Z = 1.0 (double): el fondo */
    w(0);
    return enviar(false, PRAZO_ORDEN);
}

static int v_textura(int vaga, int larg, int alt, const uint32_t *argb)
{
    if (!pronto) return G3D_FALHA;
    if (vaga < 0 || vaga >= GPU3D_TEXTURAS) return G3D_NAO;
    soltar_tex(vaga);
    if (!argb) return G3D_OK;
    if (larg < 1 || alt < 1 || larg > MAX_LADO || alt > MAX_LADO) return G3D_NAO;
    tex_t *t = &tex[vaga];
    uint32_t bytes = (uint32_t)(larg * alt) * 4;
    t->resp = pedir(bytes, &t->pg);
    if (!t->resp) return G3D_NAO;
    memcpy(t->resp, argb, bytes);
    t->id = prox_id++; t->l = larg; t->a = alt;
    if (!virgl_recurso_crear(CTX, t->id, TGT_2D, VFMT_B8G8R8A8, BIND_SAMPLER_VIEW, (uint32_t)larg, (uint32_t)alt, t->resp, bytes)) {
        devolver(&t->resp, &t->pg); memset(t, 0, sizeof *t); return G3D_FALHA;
    }
    if (!virgl_transferir(CTX, true, t->id, 0, 0, (uint32_t)larg, (uint32_t)alt, (uint32_t)larg * 4, 0, false, PRAZO_ORDEN)) {
        virgl_recurso_soltar(t->id); devolver(&t->resp, &t->pg); memset(t, 0, sizeof *t); return G3D_FALHA;
    }
    t->vista = asa();
    cmd(VC_CREAR_OBJETO, VO_SAMPLER_VIEW, 6);
    w(t->vista); w(t->id); w(VFMT_B8G8R8A8); w(0); w(0); w(0u | (1u << 3) | (2u << 6) | (3u << 9));
    return enviar(false, PRAZO_ORDEN);
}

static int v_desenhar(const gpu3d_estado_t *e, const gpu3d_vert_t *v, int n, g3d_vala_t *vala)
{
    if (!pronto || !rt_id) return G3D_FALHA;
    if (n < 3) { if (vala) *vala = enviada; return G3D_OK; }
    uint32_t bytes = (uint32_t)n * (uint32_t)sizeof(gpu3d_vert_t);
    if (bytes > VB_BYTES) return G3D_NAO;
    if (vb_desl + bytes > VB_BYTES) vb_desl = 0;
    bool tx = (e->flags & G3D_TEXTURA) && e->textura < GPU3D_TEXTURAS && tex[e->textura].id;
    asociar(VO_BLEND, blend(e));
    asociar(VO_DSA, dsa(e));
    cmd(VC_ASOCIAR_SOMBR, 0, 2); w(tx ? h_fs_tex : h_fs_cor); w(VSOMBRA_FRAGMENTOS);
    if (tx) {
        uint32_t s = amostrador(e->flags);
        cmd(VC_SAMPLER_VIEWS, 0, 3); w(VSOMBRA_FRAGMENTOS); w(0); w(tex[e->textura].vista);
        cmd(VC_ASOCIAR_SAMPLERS, 0, 3); w(VSOMBRA_FRAGMENTOS); w(0); w(s);
    }
    uint32_t dw = bytes / 4;
    cmd(VC_ESCRIBIR, 0, 11 + dw);
    w(vb_id); w(0); w(0); w(0); w(0); w(vb_desl); w(0); w(0); w(bytes); w(1); w(1);
    if (fl.n + dw <= fl.max) { memcpy(fl.p + fl.n, v, bytes); fl.n += dw; } else fl.lleno = true;
    cmd(VC_SET_VERTEX_BUF, 0, 3); w(sizeof(gpu3d_vert_t)); w(vb_desl); w(vb_id);
    cmd(VC_DIBUJAR, 0, 12);
    w(0); w((uint32_t)n); w(PIPE_PRIM_TRIANGLES); w(0); w(1); w(0); w(0); w(0); w(0); w(0); w((uint32_t)n - 1); w(0);
    vb_desl = (vb_desl + bytes + 63) & ~63u;
    n_bytes_vert += bytes;
    int r = enviar(false, PRAZO_ORDEN);
    if (vala) *vala = enviada;
    return r;
}

static int v_esperar(g3d_vala_t vala, uint32_t ms)
{
    if (!pronto) return G3D_FALHA;
    if (feita >= enviada || (vala && vala <= feita)) return G3D_OK;
    w(0);                                      /* NOP: la valla de esta entrega cubre todo lo anterior */
    return enviar(true, ms);
}

/* Trae el rectángulo (x, y, l, a) del recurso a su respaldo, esperando a la GPU. */
static int traer(uint32_t id, int larg, int x, int y, int l, int a)
{
    if (!virgl_transferir(CTX, false, id, (uint32_t)x, (uint32_t)y, (uint32_t)l, (uint32_t)a, (uint32_t)larg * 4,
                          ((uint32_t)y * (uint32_t)larg + (uint32_t)x) * 4, true, GPU3D_PRAZO_MS)) return G3D_FALHA;
    feita = enviada;
    return G3D_OK;
}

static int v_ler(uint32_t *dest, int passo_px)
{
    if (!pronto || !rt_id) return G3D_FALHA;
    if (traer(rt_id, L, 0, 0, L, A) != G3D_OK) return G3D_FALHA;
    const uint32_t *o = (const uint32_t *)rt_resp;
    for (int y = 0; y < A; y++)
        for (int x = 0; x < L; x++) dest[(uint32_t)y * (uint32_t)passo_px + (uint32_t)x] = o[(uint32_t)y * (uint32_t)L + (uint32_t)x] & 0x00FFFFFFu;
    return G3D_OK;
}

static int v4_apresentar(const g3d_apres_t *p);    /* D685: un recurso v4 (más abajo) */
static bool v_tela_ok(void) { return video_ativo() && video_formato_direto() && video_bpp() == 32 && vg_ativo(); }
static int v_apresentar(const g3d_apres_t *p)
{
    if (!pronto) return G3D_FALHA;
    bool tela_ok = v_tela_ok();
    if (!p) return tela_ok ? G3D_OK : G3D_NAO;
    if (!tela_ok) return G3D_NAO;
    if (p->v4rec) return v4_apresentar(p);
    uint32_t id; int fl_l; const uint32_t *f;
    if (p->vaga < 0) { if (!rt_id) return G3D_FALHA; id = rt_id; fl_l = L; f = (const uint32_t *)rt_resp; }
    else { if (p->vaga >= GPU3D_TEXTURAS || !tex[p->vaga].id) return G3D_NAO; id = tex[p->vaga].id; fl_l = tex[p->vaga].l; f = (const uint32_t *)tex[p->vaga].resp; }
    if (traer(id, fl_l, p->ox, p->oy, p->ol, p->oa) != G3D_OK) return G3D_FALHA;
    uint8_t *fb = video_placa();
    uint32_t pitch = video_pitch();
    int tl = (int)video_largura(), ta = (int)video_altura();
    if (p->flags & G3D_APRES_BANDAS) {
        int r[4][4], n = g3d_apres_bandas(p, tl, ta, r);
        for (int i = 0; i < n; i++) {
            for (int y = r[i][1]; y < r[i][1] + r[i][3]; y++)
                memset(fb + (uint32_t)y * pitch + (uint32_t)r[i][0] * 4, 0, (uint32_t)r[i][2] * 4);
            vg_atualizar(r[i][0], r[i][1], r[i][2], r[i][3]);
        }
    }
    for (int y = 0; y < p->da; y++) {
        const uint32_t *o = f + (uint32_t)(p->oy + (int)(((uint32_t)y * 2 + 1) * (uint32_t)p->oa / (2u * (uint32_t)p->da))) * (uint32_t)fl_l + (uint32_t)p->ox;
        uint32_t *d = (uint32_t *)(fb + (uint32_t)(p->dy + y) * pitch) + p->dx;
        if (p->dl == p->ol) { for (int x = 0; x < p->dl; x++) d[x] = o[x] & 0x00FFFFFFu; continue; }
        for (int x = 0; x < p->dl; x++) d[x] = o[(uint32_t)(((uint32_t)x * 2 + 1) * (uint32_t)p->ol / (2u * (uint32_t)p->dl))] & 0x00FFFFFFu;
    }
    vg_atualizar(p->dx, p->dy, p->dl, p->da);
    vg_descargar();
    return G3D_OK;
}

static void v_detalle(const char *fase)
{
    klog("[GPU3D] virgl %s: destino %dx%d con Z de %d bits, %u entregas, valla enviada %u y cumplida %u, %u KB de vertices, %u KB de RAM\n",
         fase, L, A, zb, n_envios, enviada, feita, n_bytes_vert >> 10, usado_kb);
}

/* La memoria es la del anfitrión (sin límite que se pueda preguntar): se da una cifra nominal de 256 MB y lo
 * que el invitado tiene en respaldos. */
static void v_memoria(uint32_t *total_kb, uint32_t *livre_kb)
{
    *total_kb = 256u * 1024u;
    *livre_kb = usado_kb < *total_kb ? *total_kb - usado_kb : 0;
}

/* La CPU no ve el destino (está en el anfitrión): el diagnóstico de sentinelas no aplica. */
static void v_vistas(g3d_vista_t *c, g3d_vista_t *z) { (void)c; (void)z; }

/* ============================================================ gpu3d v4 (D480): sombreadores programables ============
 * La libsgl entrega sombreadores en TGSI de texto (sgl_tgsi.c), uniformes, atributos, texturas y el estado de ES 2.0
 * ya resuelto; aquí se convierte en órdenes de virglrenderer sobre el mismo contexto 3D:
 *   - recursos: texturas 2D y cubo (con niveles), destinos de color (también se muestrean) y Z/esténcil; cada uno con
 *     su «sampler view» o «surface». Las subidas y lecturas pasan por una zona de paso común de 2 MB (el respaldo de
 *     todos: virtio-gpu deja asociar la misma memoria a varios recursos y QEMU copia en cada orden);
 *   - un dibujo = atributos y índices escritos con RESOURCE_INLINE_WRITE en dos anillos (vértices e índices), y todo
 *     el estado en el mismo SUBMIT_3D: framebuffer, viewport, tijera, mezcla, Z/esténcil, rasterizador, elementos de
 *     vértice, sombreadores, constantes, texturas y muestreadores. Los objetos de estado se crean la primera vez y se
 *     guardan en cachés pequeñas (al llenarse, se destruyen todos y se rehacen);
 *   - las pasadas de ES 2.0 sin salida (alvo_cor = el destino) dejan el destino en el anfitrión: la CPU lo ve solo con
 *     GPU3D_OP_V4_LER (TRANSFER_FROM_HOST_3D con valla).
 * El kernel no usa coma flotante: los reales llegan como bits y el viewport en medios píxeles se hace con fixo. */
#define V4_VB_BYTES   (2u << 20)
#define V4_IB_BYTES   (1u << 20)
#define V4_STG_PAG    512u                  /* zona de paso: 2 MB */
#define V4_MAX_UNI    256u
#define F_1000        0x447A0000u

typedef struct { uint8_t tipo, niveis, zbits, estenc; uint16_t l, a; uint32_t gid, vista, surf, fmt; } r4_t;
typedef struct { uint32_t vs, fs; bool ok; } p4_t;
typedef struct { uint8_t obj, n; uint32_t k[24][4]; uint32_t h[24]; } cache4_t;

static r4_t r4[G3D4_RECURSOS];
/* D675: los búferes de vértices residentes (GPU3D_OP_V4_BUFER): recurso del anfitrión sin respaldo en la RAM del sistema */
typedef struct { uint32_t gid, tam; } b4_t;
static b4_t b4[G3D4_BUFERES];
static uint32_t n_b4, b4_kb;
static p4_t p4[G3D4_PROGRAMAS];
static uint8_t *stg;
static uint32_t vb4_id, ib4_id, vb4_desl, ib4_desl;
static cache4_t c_bl = { .obj = VO_BLEND }, c_ds = { .obj = VO_DSA }, c_rs = { .obj = VO_RASTERIZER }, c_sm = { .obj = VO_SAMPLER_STATE }, c_ve = { .obj = VO_VERTEX_ELEMENTS };

static uint32_t cache_obter(cache4_t *c, const uint32_t k[4], bool *novo)
{
    for (int i = 0; i < c->n; i++)
        if (!memcmp(c->k[i], k, 16)) { *novo = false; return c->h[i]; }
    if (c->n >= 24) {
        for (int i = 0; i < c->n; i++) destruir(c->obj, c->h[i]);
        c->n = 0;
    }
    memcpy(c->k[c->n], k, 16);
    c->h[c->n] = asa();
    *novo = true;
    return c->h[c->n++];
}

static void v4_zerar(void)
{
    memset(r4, 0, sizeof r4); memset(p4, 0, sizeof p4); memset(b4, 0, sizeof b4); n_b4 = b4_kb = 0;
    c_bl.n = c_ds.n = c_rs.n = c_sm.n = c_ve.n = 0;
    stg = NULL; vb4_id = ib4_id = 0; vb4_desl = ib4_desl = 0;
}

/* D675: los dibujos y las limpiezas de v4 se acumulan en el flujo y se mandan juntos (cada SUBMIT_3D es un viaje de ida y
 * vuelta al anfitrión, ~0,4 ms): se manda cuando no cabe lo siguiente y antes de lo que va por fuera del flujo (subir o
 * leer por la zona de paso, soltar un recurso, un sombreador). v4_sitio deja sitio para «dw» palabras del estado. */
#define V4_RESERVA 4096u      /* el estado de un dibujo: uniformes (2 x 256 vectores), samplers y objetos, con holgura */
static void v4_sitio(uint32_t dw) { if (fl.n && fl.n + dw > fl.max) enviar(false, PRAZO_ORDEN); }

static void v4_soltar_recurso(unsigned i)
{
    r4_t *r = &r4[i];
    if (!r->tipo) return;
    destruir(VO_SAMPLER_VIEW, r->vista);
    destruir(VO_SURFACE, r->surf);
    if (fl.n) enviar(false, PRAZO_ORDEN);
    virgl_recurso_soltar(r->gid);
    memset(r, 0, sizeof *r);
}

static void v4_soltar_tudo(void)
{
    VIGIA_MARCO();   /* D493 */
    if (!pronto) { v4_zerar(); return; }
    for (unsigned i = 1; i < G3D4_RECURSOS; i++) v4_soltar_recurso(i);
    if (fl.n) enviar(false, PRAZO_ORDEN);
    if (n_b4) klog("[GPU3D] virgl v4: %u buferes de vertices residentes (%u KB) al soltar\n", n_b4, b4_kb);
    for (unsigned i = 1; i < G3D4_BUFERES; i++) if (b4[i].gid) virgl_recurso_soltar(b4[i].gid);   /* D675 */
    memset(b4, 0, sizeof b4); n_b4 = b4_kb = 0;
    for (unsigned i = 0; i < G3D4_PROGRAMAS; i++) {
        if (p4[i].vs) { destruir(VO_SHADER, p4[i].vs); destruir(VO_SHADER, p4[i].fs); }
        memset(&p4[i], 0, sizeof p4[i]);
    }
    cache4_t *cs[5] = { &c_bl, &c_ds, &c_rs, &c_sm, &c_ve };
    for (int k = 0; k < 5; k++) { for (int i = 0; i < cs[k]->n; i++) destruir(cs[k]->obj, cs[k]->h[i]); cs[k]->n = 0; }
    if (fl.n) enviar(false, PRAZO_ORDEN);
    if (vb4_id) virgl_recurso_soltar(vb4_id);
    if (ib4_id) virgl_recurso_soltar(ib4_id);
    vb4_id = ib4_id = 0;
    if (stg) { memfisica_liberar_seguidas((uint32_t)stg, V4_STG_PAG); usado_kb -= V4_STG_PAG * (PAGINA / 1024); }
    stg = NULL;
}

/* Lo que hace falta en el primer uso: la zona de paso y los dos anillos. */
static int v4_preparar(void)
{
    if (!pronto) return G3D_FALHA;
    if (stg && vb4_id) return G3D_OK;
    uint32_t f = memfisica_alocar_seguidas(V4_STG_PAG);
    if (!f) return G3D_NAO;
    memset((void *)f, 0, V4_STG_PAG * PAGINA);
    stg = (uint8_t *)f;
    usado_kb += V4_STG_PAG * (PAGINA / 1024);
    vb4_id = prox_id++; ib4_id = prox_id++;
    if (!virgl_recurso_crear(CTX, vb4_id, TGT_BUFFER, FMT_BUFFER, BIND_VERTEX_BUFFER, V4_VB_BYTES, 1, NULL, 0) ||
        !virgl_recurso_crear(CTX, ib4_id, TGT_BUFFER, FMT_BUFFER, BIND_INDEX_BUFFER, V4_IB_BYTES, 1, NULL, 0)) {
        vb4_id = ib4_id = 0;
        memfisica_liberar_seguidas((uint32_t)stg, V4_STG_PAG); stg = NULL; usado_kb -= V4_STG_PAG * (PAGINA / 1024);
        return G3D_FALHA;
    }
    return G3D_OK;
}

static int v4_caps(gpu3d_v4_caps_t *c)
{
    VIGIA_MARCO();   /* D493 */
    if (!pronto) return G3D_FALHA;
    c->bits = G3D4_C_CUBO | G3D4_C_LINHAS | G3D4_C_BUFERES | (fmt_zs ? G3D4_C_ESTENCIL : 0);   /* D675: líneas y búferes, como en Gallium */
    if (v_tela_ok()) c->bits |= G3D4_C_APRESENTAR;     /* D685: el cuadro a la pantalla desde el kernel (sin la ventana) */
    return G3D_OK;
}

static int v4_programa(unsigned id, const char *vs, unsigned nvs, const char *fs, unsigned nfs)
{
    VIGIA_MARCO();   /* D493 */
    (void)nvs; (void)nfs;
    if (!pronto) return G3D_FALHA;
    p4_t *p = &p4[id];
    if (p->vs) { destruir(VO_SHADER, p->vs); destruir(VO_SHADER, p->fs); memset(p, 0, sizeof *p); }
    if (!vs) { if (fl.n) enviar(false, PRAZO_ORDEN); return G3D_OK; }
    int r = v4_preparar();
    if (r != G3D_OK) return r;
    if (fl.n) enviar(false, PRAZO_ORDEN);     /* D675: un sombreador puede ocupar mucho: el flujo, vacío */
    p->vs = asa(); p->fs = asa();
    virgl_sombreador(&fl, p->vs, VSOMBRA_VERTICES, vs);
    virgl_sombreador(&fl, p->fs, VSOMBRA_FRAGMENTOS, fs);
    if (fl.lleno) { fl.n = 0; fl.lleno = false; memset(p, 0, sizeof *p); return G3D_NAO; }
    p->ok = true;
    return enviar(false, PRAZO_ORDEN);
}

static int v4_recurso(const gpu3d_v4_rec_t *g)
{
    VIGIA_MARCO();   /* D493 */
    if (!pronto) return G3D_FALHA;
    v4_soltar_recurso(g->id);
    if (!g->larg) return G3D_OK;
    int r = v4_preparar();
    if (r != G3D_OK) return r;
    r4_t *x = &r4[g->id];
    uint32_t gid = prox_id++, fmt = VFMT_B8G8R8A8, bind = BIND_SAMPLER_VIEW, tgt = TGT_2D, capas = 1;
    bool visto = true, superficie = false;
    if (g->tipo == G3D4_R_CUBO) { tgt = TGT_CUBO; capas = 6; }
    if (g->tipo == G3D4_R_ALVO) { bind |= BIND_RENDER_TARGET; superficie = true; }
    if (g->tipo == G3D4_R_ZE) {
        if (g->estencil) { if (!fmt_zs) return G3D_NAO; fmt = fmt_zs; }
        else fmt = g->zbits == 16 ? fmt_z16 : fmt_z24;
        bind = BIND_DEPTH_STENCIL; visto = false; superficie = true;
    }
    uint32_t niv = g->tipo == G3D4_R_ZE ? 1u : g->niveis;
    v4_sitio(64);
    if (!virgl_recurso_crear2(CTX, gid, tgt, fmt, bind, g->larg, g->alt, 1, capas, niv - 1, g->tipo == G3D4_R_ZE ? NULL : stg, V4_STG_PAG * PAGINA))
        return G3D_FALHA;
    x->tipo = (uint8_t)g->tipo; x->niveis = (uint8_t)niv; x->zbits = (uint8_t)g->zbits; x->estenc = (uint8_t)g->estencil;
    x->l = (uint16_t)g->larg; x->a = (uint16_t)g->alt; x->gid = gid; x->fmt = fmt;
    if (visto) {
        x->vista = asa();
        cmd(VC_CREAR_OBJETO, VO_SAMPLER_VIEW, 6);
        w(x->vista); w(gid); w(fmt); w(g->tipo == G3D4_R_CUBO ? (5u << 16) : 0u); w((niv - 1) << 8); w(0u | (1u << 3) | (2u << 6) | (3u << 9));
    }
    if (superficie) { x->surf = asa(); cmd(VC_CREAR_OBJETO, VO_SURFACE, 5); w(x->surf); w(gid); w(fmt); w(0); w(0); }
    return fl.n ? enviar(false, PRAZO_ORDEN) : G3D_OK;
}

/* Sube un rectángulo de una cara y nivel por la zona de paso, en tandas de filas que quepan. */
static int v4_subir(const gpu3d_v4_subir_t *s)
{
    VIGIA_MARCO();   /* D493 */
    if (!pronto) return G3D_FALHA;
    r4_t *x = &r4[s->id];
    if (!x->tipo || x->tipo == G3D4_R_ZE) return G3D_NAO;
    if (s->nivel >= x->niveis || (x->tipo != G3D4_R_CUBO && s->face)) return G3D_NAO;
    uint32_t nl = (uint32_t)x->l >> s->nivel, na = (uint32_t)x->a >> s->nivel;
    if (!nl) nl = 1;
    if (!na) na = 1;
    if (s->x + s->larg > nl || s->y + s->alt > na) return G3D_NAO;
    uint32_t fila = s->larg * 4, por_tanda = (V4_STG_PAG * PAGINA) / fila;
    if (!por_tanda) return G3D_NAO;
    if (fl.n && enviar(false, PRAZO_ORDEN) != G3D_OK) return G3D_FALHA;   /* D675: los dibujos acumulados usan lo de antes */
    for (uint32_t y = 0; y < s->alt; y += por_tanda) {
        uint32_t n = s->alt - y < por_tanda ? s->alt - y : por_tanda;
        for (uint32_t j = 0; j < n; j++) memcpy(stg + j * fila, (const uint8_t *)s->dados + (s->invertir ? s->alt - 1 - (y + j) : y + j) * s->passo, fila);
        if (!virgl_transferir2(CTX, true, x->gid, s->nivel, s->x, s->y + y, s->face, s->larg, n, fila, 0, false, PRAZO_ORDEN)) return G3D_FALHA;
    }
    return G3D_OK;
}

/* D675: un búfer de vértices residente: crearlo (o rehacerlo si cambia de tamaño), escribir en él por el flujo (en orden con los
 * dibujos) o soltarlo. gpu3d.c ya comprobó id, tamaño, rango y la memoria del programa. */
static int v4_bufer(const gpu3d_v4_bufer_t *g)
{
    VIGIA_MARCO();   /* D493 */
    if (!pronto) return G3D_FALHA;
    b4_t *b = &b4[g->id];
    if (b->gid && (!g->tam || b->tam != g->tam)) {
        if (fl.n) enviar(false, PRAZO_ORDEN);      /* los dibujos acumulados aún lo usan */
        virgl_recurso_soltar(b->gid);
        n_b4--; b4_kb -= (b->tam + 1023) / 1024;
        b->gid = b->tam = 0;
    }
    if (!g->tam) return G3D_OK;
    int r = v4_preparar();
    if (r != G3D_OK) return r;
    if (!b->gid) {
        uint32_t gid = prox_id++;
        if (!virgl_recurso_crear(CTX, gid, TGT_BUFFER, FMT_BUFFER, BIND_VERTEX_BUFFER, g->tam, 1, NULL, 0)) return G3D_NAO;
        b->gid = gid; b->tam = g->tam;
        n_b4++; b4_kb += (g->tam + 1023) / 1024;
    }
    for (uint32_t i = 0; i < g->bytes; i += 48000) {
        uint32_t n = g->bytes - i < 48000 ? g->bytes - i : 48000, dw = (n + 3) / 4;
        if (fl.n + 12 + dw > fl.max) enviar(false, PRAZO_ORDEN);
        cmd(VC_ESCRIBIR, 0, 11 + dw);
        w(b->gid); w(0); w(0); w(0); w(0); w(g->desl + i); w(0); w(0); w(n); w(1); w(1);
        fl.p[fl.n + dw - 1] = 0;
        memcpy(fl.p + fl.n, (const uint8_t *)g->dados + i, n);
        fl.n += dw;
    }
    return G3D_OK;
}

static int v4_ler(const gpu3d_v4_ler_t *g)
{
    VIGIA_MARCO();   /* D493 */
    if (!pronto) return G3D_FALHA;
    r4_t *x = &r4[g->rec];
    if (!x->tipo || x->tipo == G3D4_R_ZE || g->x + g->larg > x->l || g->y + g->alt > x->a) return G3D_NAO;
    uint32_t fila = g->larg * 4, por_tanda = (V4_STG_PAG * PAGINA) / fila;
    if (!por_tanda) return G3D_NAO;
    if (fl.n && enviar(false, PRAZO_ORDEN) != G3D_OK) return G3D_FALHA;
    for (uint32_t y = 0; y < g->alt; y += por_tanda) {
        uint32_t n = g->alt - y < por_tanda ? g->alt - y : por_tanda;
        if (!virgl_transferir2(CTX, false, x->gid, 0, g->x, g->y + y, 0, g->larg, n, fila, 0, true, GPU3D_PRAZO_MS)) return G3D_FALHA;
        feita = enviada;
        for (uint32_t j = 0; j < n; j++)
            memcpy((uint8_t *)(g->dest + (uint32_t)((int32_t)(y + j) * g->passo)), stg + j * fila, fila);
    }
    return G3D_OK;
}

/* D685: presentar un recurso v4 a pantalla completa: sus filas (de abajo arriba) por la zona de paso, en tandas, y a la
 * pantalla dadas la vuelta (y escaladas por el vecino más próximo), como v_apresentar con los de v1. */
static int v4_apresentar(const g3d_apres_t *p)
{
    VIGIA_MARCO();   /* D493 */
    if (p->v4rec >= G3D4_RECURSOS) return G3D_NAO;
    r4_t *x = &r4[p->v4rec];
    if (!x->tipo || x->tipo == G3D4_R_ZE || x->tipo == G3D4_R_CUBO || p->ox < 0 || p->oy < 0 || p->ox + p->ol > x->l || p->oy + p->oa > x->a) return G3D_NAO;
    uint32_t fila = (uint32_t)p->ol * 4u, por_tanda = (V4_STG_PAG * PAGINA) / fila;
    if (!por_tanda || !stg) return G3D_NAO;
    if (fl.n && enviar(false, PRAZO_ORDEN) != G3D_OK) return G3D_FALHA;
    uint8_t *fb = video_placa();
    uint32_t pitch = video_pitch();
    int tl = (int)video_largura(), ta = (int)video_altura();
    if (p->flags & G3D_APRES_BANDAS) {
        int r[4][4], n = g3d_apres_bandas(p, tl, ta, r);
        for (int i = 0; i < n; i++) {
            for (int y = r[i][1]; y < r[i][1] + r[i][3]; y++)
                memset(fb + (uint32_t)y * pitch + (uint32_t)r[i][0] * 4, 0, (uint32_t)r[i][2] * 4);
            vg_atualizar(r[i][0], r[i][1], r[i][2], r[i][3]);
        }
    }
    /* la columna de la fuente de cada columna de la pantalla, una vez (no una división por píxel) */
    static uint16_t xmapa[4096];
    static int xm_ol, xm_dl;
    if (p->dl > (int)(sizeof xmapa / sizeof xmapa[0])) return G3D_NAO;
    if (xm_ol != p->ol || xm_dl != p->dl) {
        for (int k = 0; k < p->dl; k++) xmapa[k] = (uint16_t)(((uint32_t)k * 2 + 1) * (uint32_t)p->ol / (2u * (uint32_t)p->dl));
        xm_ol = p->ol; xm_dl = p->dl;
    }
    /* las filas del recurso que hacen falta: [g0, g0 + oa), con g0 = alto - oy - oa (la fila 0 es la de abajo) */
    uint32_t g0 = (uint32_t)(x->a - p->oy - p->oa);
    for (uint32_t t = 0; t < (uint32_t)p->oa; t += por_tanda) {
        uint32_t n = (uint32_t)p->oa - t < por_tanda ? (uint32_t)p->oa - t : por_tanda;
        if (!virgl_transferir2(CTX, false, x->gid, 0, (uint32_t)p->ox, g0 + t, 0, (uint32_t)p->ol, n, fila, 0, true, GPU3D_PRAZO_MS)) return G3D_FALHA;
        feita = enviada;
        for (int y = 0; y < p->da; y++) {
            /* la fila de la imagen (0 arriba) que va a la fila y de la pantalla, y la del recurso que la tiene */
            uint32_t iy = ((uint32_t)y * 2u + 1u) * (uint32_t)p->oa / (2u * (uint32_t)p->da), gy = (uint32_t)p->oa - 1u - iy;
            if (gy < t || gy >= t + n) continue;
            const uint32_t *o = (const uint32_t *)(stg + (gy - t) * fila);
            uint32_t *d = (uint32_t *)(fb + (uint32_t)(p->dy + y) * pitch) + p->dx;
            if (p->dl == p->ol) { for (int k = 0; k < p->dl; k++) d[k] = o[k] & 0x00FFFFFFu; continue; }
            for (int k = 0; k < p->dl; k++) d[k] = o[xmapa[k]] & 0x00FFFFFFu;
        }
    }
    vg_atualizar(p->dx, p->dy, p->dl, p->da);
    vg_descargar();
    return G3D_OK;
}

/* ---- el estado de un dibujo */
static uint32_t v4_fator(uint32_t f)
{
    static const uint8_t t[15] = { 0x11, 1, 2, 0x12, 5, 0x15, 3, 0x13, 4, 0x14, 7, 0x17, 8, 0x18, 6 };
    return t[f > 14 ? 1 : f];
}
static uint32_t v4_est_palabra(const gpu3d_v4_est_t *e, bool on)
{
    if (!on) return 0;
    return 1u | ((e->func & 7u) << 1) | ((e->falha & 7u) << 4) | ((e->zpassa & 7u) << 7) | ((e->zfalha & 7u) << 10) |
           ((e->masc_v & 0xFFu) << 13) | ((e->masc_e & 0xFFu) << 21);
}

static void v4_framebuffer(uint32_t cor, uint32_t ze)
{
    cmd(VC_SET_FRAMEBUFFER, 0, 3); w(1); w(ze ? r4[ze].surf : 0); w(r4[cor].surf);
}

static void v4_ordenar_flujo(uint32_t desl, uint32_t bytes, uint32_t id, const uint8_t *dados_a, uint32_t stride, uint32_t nv, uint32_t comps)
{
    /* escribe nv vértices de «comps» floats de dados_a (con paso stride) seguidos en el búfer id desde desl, en tandas */
    uint32_t por = 12000 / comps;
    (void)bytes;
    for (uint32_t i = 0; i < nv; i += por) {
        uint32_t n = nv - i < por ? nv - i : por, dw = n * comps;
        if (fl.n + 12 + dw > fl.max) enviar(false, PRAZO_ORDEN);
        cmd(VC_ESCRIBIR, 0, 11 + dw);
        w(id); w(0); w(0); w(0); w(0); w(desl + i * comps * 4); w(0); w(0); w(dw * 4); w(1); w(1);
        for (uint32_t k = 0; k < n; k++) { memcpy(fl.p + fl.n, dados_a + (i + k) * stride, comps * 4); fl.n += comps; }
    }
}

static int v4_desenhar(const gpu3d_v4_des_t *d)
{
    VIGIA_MARCO();   /* D493 */
    if (!pronto) return G3D_FALHA;
    p4_t *pg = &p4[d->programa];
    r4_t *rc = &r4[d->alvo_cor], *rz = d->alvo_ze ? &r4[d->alvo_ze] : NULL;
    if (!pg->ok || rc->tipo != G3D4_R_ALVO || (rz && (rz->tipo != G3D4_R_ZE || rz->l != rc->l || rz->a != rc->a))) return G3D_NAO;
    if (d->modo < G3D4_PRIM_LINHAS || d->modo > G3D4_PRIM_LEQUE) return G3D_NAO;   /* D675: líneas también (los números son los de Gallium) */
    if (d->e.est_on && (!rz || !rz->estenc)) return G3D_NAO;
    for (int et = 0; et < 2; et++)
        for (unsigned i = 0; i < d->namostras[et]; i++) {
            const gpu3d_v4_amostra_t *a = &d->am[et][i];
            if (!a->rec || a->rec >= G3D4_RECURSOS || !r4[a->rec].vista || r4[a->rec].tipo == G3D4_R_ZE) return G3D_NAO;
        }
    /* 1. los datos: vértices (cada atributo en su zona del anillo) e índices */
    uint32_t nat = d->natrib ? d->natrib : 1, tot = 0, off[G3D4_ATRIBS], comps[G3D4_ATRIBS];
    for (unsigned i = 0; i < nat; i++) {
        comps[i] = i < d->natrib && d->at[i].ativo ? d->at[i].comps : 4;
        off[i] = tot;
        if (i < d->natrib && d->at[i].ativo == 2) {      /* D675: de un búfer residente: que el rango quepa en él */
            const gpu3d_v4_atrib_t *a = &d->at[i];
            const b4_t *b = &b4[a->cte[0]];
            uint64_t fim = (uint64_t)a->dados + (uint64_t)(d->nverts - 1) * a->passo + comps[i] * (a->cte[1] == G3D4_AT_UNORM8 ? 1u : 4u);
            if (!b->gid || fim > b->tam) return G3D_NAO;
            continue;
        }
        tot += (d->nverts * comps[i] * 4 + 15) & ~15u;
    }
    if (tot > V4_VB_BYTES) return G3D_NAO;
    if (vb4_desl + tot > V4_VB_BYTES) vb4_desl = 0;
    uint32_t base = vb4_desl;
    v4_sitio(V4_RESERVA);     /* D675: antes se mandaba lo anterior siempre; ahora solo si no cabe */
    for (unsigned i = 0; i < nat; i++) {
        if (i < d->natrib && d->at[i].ativo == 2) continue;      /* D675: ya está en la GPU */
        if (i < d->natrib && d->at[i].ativo)
            v4_ordenar_flujo(base + off[i], 0, vb4_id, (const uint8_t *)d->at[i].dados, d->at[i].passo, d->nverts, comps[i]);
        else {
            uint32_t cte[4] = { 0, 0, 0, F_1 };
            if (i < d->natrib) memcpy(cte, d->at[i].cte, 16);
            uint32_t por = 3000;      /* el mismo vec4 repetido nverts veces */
            for (uint32_t v = 0; v < d->nverts; v += por) {
                uint32_t n = d->nverts - v < por ? d->nverts - v : por, dw = n * 4;
                if (fl.n + 12 + dw > fl.max) enviar(false, PRAZO_ORDEN);
                cmd(VC_ESCRIBIR, 0, 11 + dw);
                w(vb4_id); w(0); w(0); w(0); w(0); w(base + off[i] + v * 16); w(0); w(0); w(dw * 4); w(1); w(1);
                for (uint32_t k = 0; k < n; k++) { memcpy(fl.p + fl.n, cte, 16); fl.n += 4; }
            }
        }
    }
    vb4_desl = (base + tot + 63) & ~63u;
    uint32_t ib_off = 0;
    if (d->tipo_ind) {
        uint32_t bytes = (d->n * d->tipo_ind + 3) & ~3u;
        if (bytes > V4_IB_BYTES) return G3D_NAO;
        if (ib4_desl + bytes > V4_IB_BYTES) ib4_desl = 0;
        ib_off = ib4_desl;
        for (uint32_t i = 0; i < d->n; i += 12000) {
            uint32_t n = d->n - i < 12000 ? d->n - i : 12000, dw = (n * d->tipo_ind + 3) / 4;
            if (fl.n + 12 + dw > fl.max) enviar(false, PRAZO_ORDEN);
            cmd(VC_ESCRIBIR, 0, 11 + dw);
            w(ib4_id); w(0); w(0); w(0); w(0); w(ib_off + i * d->tipo_ind); w(0); w(0); w(dw * 4); w(1); w(1);
            fl.p[fl.n + dw - 1] = 0;
            memcpy(fl.p + fl.n, (const uint8_t *)d->indices + i * d->tipo_ind, n * d->tipo_ind);
            fl.n += dw;
        }
        ib4_desl = (ib_off + bytes + 63) & ~63u;
    }
    /* 2. el estado */
    v4_sitio(V4_RESERVA);     /* D675: que el estado quepa entero tras los vértices */
    const gpu3d_v4_estado_t *e = &d->e;
    v4_framebuffer(d->alvo_cor, d->alvo_ze);
    cmd(VC_SET_VIEWPORT, 0, 7); w(0);
    w(g3d_float_de_fixo(e->vp[2], 1)); w(g3d_float_de_fixo(e->vp[3], 1)); w(e->z_escala);
    w(g3d_float_de_fixo(2 * e->vp[0] + e->vp[2], 1)); w(g3d_float_de_fixo(2 * e->vp[1] + e->vp[3], 1)); w(e->z_trasl);
    {
        int x0 = 0, y0 = 0, x1 = rc->l, y1 = rc->a;
        if (e->tij_on) {
            x0 = e->tij[0] > 0 ? e->tij[0] : 0; y0 = e->tij[1] > 0 ? e->tij[1] : 0;
            x1 = e->tij[0] + e->tij[2] < x1 ? e->tij[0] + e->tij[2] : x1; y1 = e->tij[1] + e->tij[3] < y1 ? e->tij[1] + e->tij[3] : y1;
            if (x1 < x0) x1 = x0;
            if (y1 < y0) y1 = y0;
        }
        cmd(VC_TIJERA, 0, 3); w(0); w((uint32_t)x0 | ((uint32_t)y0 << 16)); w((uint32_t)x1 | ((uint32_t)y1 << 16));
    }
    { cmd(VC_COR_MEZCLA, 0, 4); for (int i = 0; i < 4; i++) w(e->cor_mez[i]); }
    { cmd(VC_STENCIL_REF, 0, 1); w((e->est[0].ref & 0xFFu) | ((e->est[1].ref & 0xFFu) << 8)); }
    bool novo;
    uint32_t k[4] = { 0, 0, 0, 0 }, h;
    /* mezcla */
    {
        uint32_t rt = (e->masc_cor & 15u) << 27;
        if (e->mez_on) rt |= 1u | ((e->eq_rgb & 7u) << 1) | (v4_fator(e->src_rgb) << 4) | (v4_fator(e->dst_rgb) << 9) |
                             ((e->eq_a & 7u) << 14) | (v4_fator(e->src_a) << 17) | (v4_fator(e->dst_a) << 22);
        k[0] = rt;
        h = cache_obter(&c_bl, k, &novo);
        if (novo) { cmd(VC_CREAR_OBJETO, VO_BLEND, 11); w(h); w(0); w(0); w(rt); for (int i = 1; i < 8; i++) w(0); }
        asociar(VO_BLEND, h);
    }
    /* Z y esténcil */
    {
        uint32_t s0 = e->z_on ? (1u | (e->z_escrita ? 2u : 0u) | ((e->z_func & 7u) << 2)) : 0u;
        uint32_t s1 = v4_est_palabra(&e->est[0], e->est_on), s2 = v4_est_palabra(&e->est[1], e->est_on);
        k[0] = s0; k[1] = s1; k[2] = s2; k[3] = 0;
        h = cache_obter(&c_ds, k, &novo);
        if (novo) { cmd(VC_CREAR_OBJETO, VO_DSA, 5); w(h); w(s0); w(s1); w(s2); w(0); }
        asociar(VO_DSA, h);
    }
    /* rasterizador: recorte por Z, tijera siempre activa (un rectángulo entero si no hay), cull, orientación, offset */
    {
        uint32_t s0 = (1u << 1) | ((e->cull & 3u) << 8) | (1u << 14) | (e->frente_ccw ? 1u << 15 : 0u) | (e->off_on ? 1u << 20 : 0u) | (1u << 29) | (1u << 30);
        uint32_t ll = d->modo >= G3D4_PRIM_LINHAS && d->modo <= G3D4_PRIM_TIRA_L && e->linha_larg ? e->linha_larg : F_1;   /* D675: grosor de línea */
        k[0] = s0; k[1] = e->off_on ? e->off_fator : 0; k[2] = e->off_on ? e->off_unid : 0; k[3] = ll;
        h = cache_obter(&c_rs, k, &novo);
        if (novo) { cmd(VC_CREAR_OBJETO, VO_RASTERIZER, 9); w(h); w(s0); w(F_1); w(0); w(0); w(ll); w(k[2]); w(k[1]); w(0); }
        asociar(VO_RASTERIZER, h);
    }
    /* elementos de vértice: el atributo i en el hueco i, con su formato (1 a 4 floats) */
    {
        /* D675: el bit 2 de cada cuarteto: bytes normalizados (R8.._UNORM, 64 a 67) en vez de floats (R32.._FLOAT, 28 a 31) */
        uint32_t kk[4] = { 0, 0, 0, 0 };
        for (unsigned i = 0; i < nat; i++) {
            uint32_t u8 = i < d->natrib && d->at[i].ativo == 2 && d->at[i].cte[1] == G3D4_AT_UNORM8;
            kk[i / 8] |= ((comps[i] - 1u) | (u8 << 2)) << (4 * (i % 8));
        }
        kk[2] = nat;
        h = cache_obter(&c_ve, kk, &novo);
        if (novo) {
            cmd(VC_CREAR_OBJETO, VO_VERTEX_ELEMENTS, 1 + 4 * nat);
            w(h);
            for (unsigned i = 0; i < nat; i++) {
                uint32_t u8 = (kk[i / 8] >> (4 * (i % 8) + 2)) & 1u;
                w(0); w(0); w(i); w((u8 ? 64u : 28u) + comps[i] - 1u);   /* 28..31 = R32[G32[B32[A32]]]_FLOAT; 64..67 = R8.._UNORM */
            }
        }
        asociar(VO_VERTEX_ELEMENTS, h);
    }
    cmd(VC_ASOCIAR_SOMBR, 0, 2); w(pg->vs); w(VSOMBRA_VERTICES);
    cmd(VC_ASOCIAR_SOMBR, 0, 2); w(pg->fs); w(VSOMBRA_FRAGMENTOS);
    for (int et = 0; et < 2; et++) {
        uint32_t st = et ? VSOMBRA_FRAGMENTOS : VSOMBRA_VERTICES;
        if (d->nunif[et]) {
            uint32_t n = d->nunif[et] * 4;
            cmd(VC_CONSTANTES, 0, 2 + n); w(st); w(0);
            memcpy(fl.p + fl.n, (const void *)d->unif[et], n * 4); fl.n += n;
        }
        uint32_t na = d->namostras[et];
        if (na) {
            uint32_t sm[G3D4_AMOSTRAS];
            cmd(VC_SAMPLER_VIEWS, 0, 2 + na); w(st); w(0);
            for (uint32_t i = 0; i < na; i++) w(r4[d->am[et][i].rec].vista);
            for (uint32_t i = 0; i < na; i++) {
                const gpu3d_v4_amostra_t *a = &d->am[et][i];
                static const uint8_t mip[3] = { 2, 0, 1 }, env[3] = { 0, 2, 4 };
                uint32_t s0 = (uint32_t)env[a->wrap_s > 2 ? 1 : a->wrap_s] | ((uint32_t)env[a->wrap_t > 2 ? 1 : a->wrap_t] << 3) | (2u << 6) |
                              ((a->min_img & 1u) << 9) | ((uint32_t)mip[a->min_mip > 2 ? 0 : a->min_mip] << 11) | ((a->mag_img & 1u) << 13);
                uint32_t kk[4] = { s0, 0, 0, 0 };
                h = cache_obter(&c_sm, kk, &novo);
                if (novo) { cmd(VC_CREAR_OBJETO, VO_SAMPLER_STATE, 9); w(h); w(s0); w(0); w(0); w(F_1000); w(0); w(0); w(0); w(0); }
                sm[i] = h;
            }
            cmd(VC_ASOCIAR_SAMPLERS, 0, 2 + na); w(st); w(0);
            for (uint32_t i = 0; i < na; i++) w(sm[i]);
        }
    }
    /* 3. los vértices y el dibujo */
    cmd(VC_SET_VERTEX_BUF, 0, 3 * nat);
    for (unsigned i = 0; i < nat; i++) {
        if (i < d->natrib && d->at[i].ativo == 2) { w(d->at[i].passo); w(d->at[i].dados); w(b4[d->at[i].cte[0]].gid); }   /* D675 */
        else { w(comps[i] * 4); w(base + off[i]); w(vb4_id); }
    }
    if (d->tipo_ind) { cmd(VC_INDICES, 0, 3); w(ib4_id); w(d->tipo_ind); w(ib_off); }
    cmd(VC_DIBUJAR, 0, 12);
    w(0); w(d->n); w(d->modo); w(d->tipo_ind ? 1u : 0u); w(1); w(0); w(0); w(0); w(0); w(0); w(d->nverts - 1); w(0);
    if (fl.lleno) { fl.n = 0; fl.lleno = false; klog("[GPU3D] virgl v4: el estado de un dibujo no cabe en el SUBMIT_3D\n"); return G3D_NAO; }
    n_bytes_vert += tot;
    v4_sitio(V4_RESERVA);     /* D675: se queda en el flujo con los siguientes */
    return G3D_OK;
}

static int v4_limpar(const gpu3d_v4_limpar_t *g)
{
    VIGIA_MARCO();   /* D493 */
    if (!pronto) return G3D_FALHA;
    r4_t *rc = &r4[g->alvo_cor];
    if (!g->alvo_cor || rc->tipo != G3D4_R_ALVO) return G3D_NAO;
    r4_t *rz = g->alvo_ze ? &r4[g->alvo_ze] : NULL;
    if (rz && rz->tipo != G3D4_R_ZE) return G3D_NAO;
    uint32_t b = (g->mascara & 1 ? PIPE_CLEAR_COLOR0 : 0) | (rz && (g->mascara & 2) ? PIPE_CLEAR_DEPTH : 0) |
                 (rz && rz->estenc && (g->mascara & 4) ? PIPE_CLEAR_STENCIL : 0);
    if (!b) return G3D_OK;
    v4_sitio(64);
    v4_framebuffer(g->alvo_cor, g->alvo_ze);
    cmd(VC_TIJERA, 0, 3); w(0); w(0); w((uint32_t)rc->l | ((uint32_t)rc->a << 16));
    cmd(VC_LIMPIAR, 0, 8);
    w(b); w(g->cor[0]); w(g->cor[1]); w(g->cor[2]); w(g->cor[3]); w(g->z_lo); w(g->z_hi); w(g->est);
    return G3D_OK;            /* D675: en el flujo, con los dibujos */
}

static const gpu3d_v4_driver_t v4_driver = {   /* D493: con nombre, nunca por posición */
    .caps = v4_caps,
    .programa = v4_programa,
    .recurso = v4_recurso,
    .subir = v4_subir,
    .desenhar = v4_desenhar,
    .limpar = v4_limpar,
    .ler = v4_ler,
    .soltar_tudo = v4_soltar_tudo,
    .bufer = v4_bufer,
};

const gpu3d_driver_t gpu3d_virgl = {
    "virgl", v_iniciar, v_alvo, v_limpar, v_textura, v_desenhar, v_esperar, v_ler, v_desligar, v_detalle, v_memoria,
    "virgl", NULL, 0, v_vistas,
    NULL, NULL, NULL, NULL, NULL,
    v_apresentar,
    NULL, NULL,
    &v4_driver,
};
