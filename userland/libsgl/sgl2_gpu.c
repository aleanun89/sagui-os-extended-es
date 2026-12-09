// SPDX-License-Identifier: GPL-3.0-only
/* sgl2_gpu.c - SaguiGL 2.0 por la GPU: el backend de gpu3d v4 (D480).
 *
 * Con un driver de gpu3d que anuncia v4 (hoy VirGL: QEMU y Proxmox), un dibujo de ES 2.0 no pasa por el
 * rasterizador de la CPU: el programa enlazado se traduce una vez de RI a TGSI en texto (sgl_tgsi.c), se sube a la
 * GPU, y cada glDrawArrays/glDrawElements manda atributos, índices, uniformes, texturas y el estado de ES 2.0 ya
 * resuelto (mezcla, Z, esténcil, tijera, máscaras, viewport). Los destinos (el framebuffer por defecto, una textura
 * o un renderbuffer de un FBO) viven en la GPU mientras se dibuja: «sujo» marca el que tiene un contenido más nuevo
 * que la CPU, y cualquier cosa que lea o escriba ese destino con la CPU (un dibujo por la CPU, glReadPixels,
 * glCopyTex*, el cambio de cuadro de EGL, glFinish) lo trae antes con sgl2_gpu_sincronizar(). Al revés, cada objeto
 * tiene un número de versión de lo que escribió la CPU y se sube de nuevo cuando cambia.
 *
 * Lo que no hace la GPU lo hace la CPU, dibujo a dibujo y sin colgar: puntos y líneas, un programa que no se
 * traduce, una textura o destino que no cabe, una textura de profundidad (D486: ni se muestrea ni es el Z de un FBO en la GPU), el esténcil en un anfitrión sin formato Z+esténcil, un error de la GPU
 * (entonces se apaga la GPU en este proceso y todo sigue por la CPU). La primera vez que se abre la GPU hay una
 * autoprueba que dibuja una escena por la CPU y por la GPU con la misma tubería de ES 2.0 y compara los píxeles.
 *
 * Limitaciones documentadas (docs/saguigl2.md): el Z y el esténcil viven solo en la GPU (si un dibujo cae a la CPU
 * en mitad de un cuadro, la CPU usa el suyo); los destinos son el nivel 0 y la cara 0 de una textura; no hay VBO
 * residentes (los atributos se envían con cada dibujo). */
#include "sgl2.h"
#include "sgl_tgsi.h"
#include "sgl_r600.h"   /* D491: el código de las R6xx/R7xx */
#include "sgl_r500.h"   /* D490: el código de las R5xx */
#include "sgl_intel.h"  /* D518: la ISA de las EU de Intel Gen9/Gen12 */
#include "sgl_gcn.h"    /* D642: la ISA de GCN 3 (Carrizo) */

#ifdef SGL_ANFITRIAO
#include "../../kernel/inc/abi.h"
#define G_TEM_KERNEL 0
#else
#define G_TEM_KERNEL 1
#endif

typedef gpu3d_v4_atrib_t v4_atrib_t;

/* de sgl.c (la ES 1.1 de siempre): la autoprueba usa un contexto en memoria, y la GPU de ES 1.1 y la de ES 2.0 no se mezclan */
struct sgl_ctx *sgl_criar_contexto_mem(uint32_t *px, int larg, int alt, int zbits);
struct sgl_ctx *sgl_contexto_atual(void);
void sgl_usar_contexto(struct sgl_ctx *c);
void sgl_destruir_contexto(struct sgl_ctx *c);
int  sgl_gpu_ativa(void);

#define ID_NEGRO2D   1
#define ID_NEGROCUBO 2
#define ID_PRIMEIRO  3
#define SLOT_LIMPAR  (G3D4_PROGRAMAS - 1)

#define MOT_MAX 12
static struct {
    int      estado;          /* 0 sin intentar, 1 abierta, -1 no hay o falló */
    int      modo;            /* 0 CPU, 1 auto, 2 auto sin autoprueba */
    int      ctxs, epoca, provando, provado;
    int      inv_frente;      /* la GPU del anfitrión da la vuelta a las caras de frente (lo detecta la autoprueba) */
    uint8_t  id_usado[G3D4_RECURSOS];
    uint8_t  slot_usado[G3D4_PROGRAMAS];
    gpu3d_v4_caps_t caps;     /* caps.formato (G3D4_FMT_*) decide el traductor de los programas: ver «programas» */
    unsigned n_des, n_lim, n_cpu;
    /* D490: lo propio de la R500 (sgl_r500.c), solo con caps.formato == G3D4_FMT_R500 */
    uint32_t r5_opcoes;       /* SGL_R5_OP_* que decidió la autoprueba */
    uint32_t r5_sem;          /* R5S_*: lo que la autoprueba vio mal y va por la CPU */
    uint32_t gcn_sem;         /* D642: G4V4_SEM_* que la autoprueba de GCN vio mal (se suma a formato_info al traducir) */
    int      gcn_mip_nao;     /* D642: la autoprueba de GCN vio mal los niveles: las texturas con mipmaps, por la CPU */
    sgl_r5_prog_t r5_limpar;  /* el programa de las limpiezas parciales */
    char     r5_mot[8][72]; unsigned r5_motn[8]; int r5_nmot;   /* por qué hay programas que van por la CPU */
    unsigned r5_trad, r5_var;  /* traducciones y variantes */
    char     r5_res[16][128]; int r5_nres;                       /* el resultado de cada escena de la autoprueba */
    /* por qué cada dibujo o limpieza volvió a la CPU, contado por motivo (motivo, sgl2_gpu_motivos y una línea por motivo
     * en el registro del kernel al cerrar la sesión: motivos_anotar) */
    char     mot[MOT_MAX][80]; unsigned motn[MOT_MAX], mot_ano[MOT_MAX]; int nmot; unsigned mot_outros;
    int      z16e_nao;        /* el driver no tiene Z de 16 con esténcil (R6xx/R7xx: solo DEPTH_8_24): se pide el de 24 */
} G = { .modo = 1, .epoca = 1 };

/* D490/D491: la GPU quiere los programas en el código de la R500 (todo el programa de una vez, con variantes) */
#define G_R500 (G.caps.formato == G3D4_FMT_R500)

/* D490: lo que la autoprueba de la R500 puede apagar (va por la CPU) */
#define R5S_MIP    0x01u
#define R5S_CUBO   0x02u
#define R5S_EST    0x04u
#define R5S_FBO    0x08u

/* ------------------------------------------------------------ las llamadas al kernel */
#if G_TEM_KERNEL
static int op(unsigned o, unsigned a, unsigned b, unsigned c, const void *ptr)
{
    gpu3d_pedido_t q;
    q.op = o; q.a = a; q.b = b; q.c = c; q.ptr = (unsigned)ptr; q.bytes = 0;
    return info_sistema(INFO_GPU3D_OP, &q, sizeof q);
}
#define P32(x) ((unsigned)(unsigned long)(x))   /* los punteros del ABI de gpu3d son de 32 bits */
#else
/* D490: en el PC, una GPU de mentira puede enchufarse aquí (tests/sgl/r500_falso.c, con SGL2_R500_FALSO=1): los punteros
 * del ABI son de 32 bits, así que en el anfitrión se pasan como asas de una tabla (sgl2_ptr las deshace). */
int (*sgl2_op_anfitriao)(unsigned o, unsigned a, unsigned b, unsigned c, const void *ptr);
static const void *ptr_tab[1 << 16];
static unsigned ptr_prox;
static unsigned p32_anfitriao(const void *p)
{
    if (!p) return 0;
    ptr_prox = (ptr_prox + 1) & 0xFFFFu;
    if (!ptr_prox) ptr_prox = 1;
    ptr_tab[ptr_prox] = p;
    return ptr_prox;
}
const void *sgl2_ptr(unsigned h) { return h ? ptr_tab[h & 0xFFFFu] : NULL; }
static int op(unsigned o, unsigned a, unsigned b, unsigned c, const void *ptr)
{
    return sgl2_op_anfitriao ? sgl2_op_anfitriao(o, a, b, c, ptr) : GPU3D_SEM_SUPORTE;
}
#define P32(x) p32_anfitriao((const void *)(x))
#endif
static uint32_t fb(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static int env_zero(const char *nome)
{
#if G_TEM_KERNEL
    const char *e = obter_env(nome);
    return e && e[0] == '0';
#else
    (void)nome; return 0;
#endif
}
static int env_um(const char *nome)
{
#if G_TEM_KERNEL
    const char *e = obter_env(nome);
    return e && e[0] == '1';
#else
    (void)nome; return 0;
#endif
}

void sgl2_gpu_modo(int modo) { G.modo = modo; }
int  sgl2_gpu_estado(void) { return G.estado; }
void sgl2_gpu_contadores(unsigned *des, unsigned *lim, unsigned *cpu) { if (des) *des = G.n_des; if (lim) *lim = G.n_lim; if (cpu) *cpu = G.n_cpu; }

/* ------------------------------------------------------------ recursos y programas */
static int res_ok(const s2_gres_t *g) { return g->id && g->epoca == (uint32_t)G.epoca; }

static uint32_t id_novo(void)
{
    for (int i = ID_PRIMEIRO; i < G3D4_RECURSOS; i++) if (!G.id_usado[i]) { G.id_usado[i] = 1; return (uint32_t)i; }
    return 0;
}

void sgl2_gpu_soltar(s2_gres_t *g)
{
    if (!g->id) return;
    if (g->epoca == (uint32_t)G.epoca && G.estado > 0) {
        gpu3d_v4_rec_t r = { g->id, g->tipo, 0, 0, 0, 0, 0, 0 };
        op(GPU3D_OP_V4_RECURSO, 0, 0, 0, &r);
        if (g->id < G3D4_RECURSOS) G.id_usado[g->id] = 0;
    }
    memset(g, 0, sizeof *g);
}

/* ------------------------------------------------------------ por qué se vuelve a la CPU
 * Cada vuelta a la CPU suma uno a su motivo (hasta MOT_MAX distintos; el resto, «otros»). sgl2_gpu_motivos los da en
 * texto (es20conf, es20ext, es20demo --informe) y motivos_anotar escribe en el registro del kernel una línea por motivo
 * con lo que sumó desde la última vez, al cerrar la sesión o apagar la GPU: nunca una línea por dibujo. */
static void motivo(const char *m)
{
    for (int i = 0; i < G.nmot; i++) if (!compara_texto(G.mot[i], m)) { G.motn[i]++; return; }
    if (G.nmot < MOT_MAX) { copia_texto(G.mot[G.nmot], m, sizeof G.mot[0]); G.motn[G.nmot] = 1; G.mot_ano[G.nmot] = 0; G.nmot++; }
    else G.mot_outros++;
}
/* un dibujo que la GPU devuelve a la CPU: cuenta y dice por qué (siempre 0, para «return cpu(...)») */
static int cpu(const char *m) { G.n_cpu++; motivo(m); return 0; }

static int gpu_pronta(sgl2_ctx_t *c);
static void motivos_anotar(void)
{
    if (G.estado <= 0) return;
    char t[128];
    for (int i = 0; i < G.nmot; i++) {
        if (G.motn[i] == G.mot_ano[i]) continue;
        formatar_texto(t, sizeof t, "por la CPU: %u x %s", G.motn[i] - G.mot_ano[i], G.mot[i]);
        sgl2_gpu_anotar(t);
        G.mot_ano[i] = G.motn[i];
    }
}

/* glGetString(GL_RENDERER): el camino de verdad. Si la sesión de la GPU aún no se abrió se abre ahora (con su autoprueba),
 * para que un programa que lo pregunta antes de dibujar (glmark2) vea lo que se usará; si luego la GPU se apaga, la
 * siguiente consulta dice «CPU». */
const char *sgl2_gpu_nome(void)
{
    if (G.estado == 0 && G.modo && sgl2_C) (void)gpu_pronta(sgl2_C);
    if (G.estado <= 0 || !G.modo) return "SaguiGL 2.0 (CPU)";
    switch (G.caps.formato) {
    case G3D4_FMT_R600: return (G.caps.formato_info & R6V4_CAPS_R7) ? "SaguiGL 2.0 (Radeon R7xx)" : "SaguiGL 2.0 (Radeon R6xx)";
    case G3D4_FMT_R500: return "SaguiGL 2.0 (Radeon R5xx)";
    case G3D4_FMT_GCN: return "SaguiGL 2.0 (Radeon GCN)";
    case G3D4_FMT_INTEL: return I4V4_CAPS_GEN(G.caps.formato_info) >= 12 ? "SaguiGL 2.0 (Intel Gen12)" : "SaguiGL 2.0 (Intel Gen9)";
    case G3D4_FMT_TGSI: return "SaguiGL 2.0 (VirGL)";
    default: return "SaguiGL 2.0 (GPU)";
    }
}

int sgl2_gpu_motivos(char *s, int max)
{
    int n = 0;
    if (max < 1) return 0;
    s[0] = 0;
    for (int i = 0; i < G.nmot && n < max; i++) n += formatar_texto(s + n, (size_t)(max - n), "  por la CPU: %u x %s\n", G.motn[i], G.mot[i]);
    if (G.mot_outros && n < max) n += formatar_texto(s + n, (size_t)(max - n), "  por la CPU: %u x otros motivos\n", G.mot_outros);
    return n < max ? n : max - 1;
}

/* apaga la GPU en este proceso: todo sigue por la CPU (lo pendiente en la GPU se pierde) */
static void falhar(const char *por_que)
{
    if (G.estado <= 0) return;
    {
        char t[96];
        formatar_texto(t, sizeof t, "GPU apagada en este proceso: %s", por_que);
        motivos_anotar();
        sgl2_gpu_anotar(t);
    }
    G.estado = -1;
    G.epoca++;
    memset(G.id_usado, 0, sizeof G.id_usado);
    memset(G.slot_usado, 0, sizeof G.slot_usado);
    op(GPU3D_OP_FECHAR, 0, 0, 0, 0);
}

static int op_v4(unsigned o, const void *ptr)
{
    int r = op(o, 0, 0, 0, ptr);
    if (r < 0) { falhar("la GPU no responde"); return -1; }
    return r;      /* 0 bien, 1 no lo hace */
}

static int crear(s2_gres_t *g, int tipo, int l, int a, int niv, int zbits, int est)
{
    uint32_t id = id_novo();
    if (!id) return 0;
    gpu3d_v4_rec_t r = { id, (unsigned)tipo, (unsigned)l, (unsigned)a, (unsigned)niv, (unsigned)zbits, (unsigned)est, 0 };
    if (op_v4(GPU3D_OP_V4_RECURSO, &r) != 0) { if (G.estado > 0) G.id_usado[id] = 0; return 0; }
    memset(g, 0, sizeof *g);
    g->id = id; g->epoca = (uint32_t)G.epoca; g->l = l; g->a = a; g->niv = niv; g->tipo = (uint8_t)tipo; g->zest = (uint8_t)est; g->zbits = (uint8_t)zbits;
    return 1;
}

static int subir(const s2_gres_t *g, int nivel, int face, int l, int a, const uint32_t *px, int passo_bytes, int invertir)
{
    gpu3d_v4_subir_t s = { g->id, (unsigned)nivel, (unsigned)face, 0, 0, (unsigned)l, (unsigned)a, P32(px), (unsigned)passo_bytes, (unsigned)invertir };
    return op_v4(GPU3D_OP_V4_SUBIR, &s) == 0;
}

/* una textura de ES 2.0 en la GPU: crearla (o rehacerla si cambió de forma) y subir todos sus niveles si cambió.
 * 0: no está en la GPU; con una textura completa, tex_mot dice por qué */
static const char *tex_mot;
static uint32_t tex_gpu(s2_tex_t *t)
{
    tex_mot = "textura que no se pudo poner en la GPU";
    if (!sgl2_tex_completa(t)) return 0;
    int cubo = t->alvo == GL_TEXTURE_CUBE_MAP, nf = cubo ? 6 : 1;
    s2_nivel_t *n0 = &t->niv[0][0];
    if (n0->z) { tex_mot = "muestrea una textura de profundidad (D486)"; return 0; }    /* D486: solo existe en la CPU */
    if (G_R500 && (((G.r5_sem & R5S_MIP) && t->nniv > 1) || ((G.r5_sem & R5S_CUBO) && cubo))) {   /* D490 */
        tex_mot = "textura con mipmaps o cubo (apagado por la autoprueba R500)"; return 0;
    }
    if (G.caps.formato == G3D4_FMT_GCN) {   /* D642 */
        if (cubo) { tex_mot = "textura cubo (por la CPU en GCN)"; return 0; }
        if (G.gcn_mip_nao && t->nniv > 1) { tex_mot = "textura con mipmaps (apagado por la autoprueba de GCN)"; return 0; }
    }
    if (n0->larg > (int)G.caps.max_lado || n0->alt > (int)G.caps.max_lado) { tex_mot = "textura mas grande que el maximo de la GPU"; return 0; }
    int tipo = cubo ? G3D4_R_CUBO : G3D4_R_ALVO;
    int nuevo = 0;
    if (res_ok(&t->g) && (t->g.l != n0->larg || t->g.a != n0->alt || t->g.tipo != tipo || (cubo && t->g.niv != t->nniv))) sgl2_gpu_soltar(&t->g);
    if (t->g.id && !res_ok(&t->g)) memset(&t->g, 0, sizeof t->g);
    if (!t->g.id) {
        if (!crear(&t->g, tipo, n0->larg, n0->alt, t->nniv, 0, 0)) { tex_mot = "el driver no creo la textura"; return 0; }
        nuevo = 1;
    }
    /* los mipmaps de una textura renderizable pueden faltar en la GPU (se creó con menos niveles): se rehace */
    if (!nuevo && t->g.niv < t->nniv) {
        sgl2_gpu_soltar(&t->g);
        if (!crear(&t->g, tipo, n0->larg, n0->alt, t->nniv, 0, 0)) { tex_mot = "el driver no creo la textura"; return 0; }
        nuevo = 1;
    }
    if (nuevo || t->g.ver != t->ver) {
        for (int f = 0; f < nf; f++)
            for (int k = 0; k < t->nniv; k++) {
                s2_nivel_t *n = &t->niv[f][k];
                if (!subir(&t->g, k, f, n->larg, n->alt, n->px, n->larg * 4, 0)) { tex_mot = "no se pudo subir la textura"; return 0; }
            }
        t->g.ver = t->ver;
    }
    return t->g.id;
}

/* el destino de un dibujo: su color y su Z/esténcil en la GPU, al día con la CPU (0: alvo_mot dice por qué no) */
static const char *alvo_mot;
static int alvo_gpu(sgl2_ctx_t *c, s2_alvo_t *a)
{
    (void)c;
    s2_gres_t *g = a->g;
    int nuevo = 0;
    alvo_mot = "destino: sin memoria";
    if (g->id && !res_ok(g)) memset(g, 0, sizeof *g);
    if (g->id && (g->l != a->larg || g->a != a->alt)) sgl2_gpu_soltar(g);
    if (!g->id) {
        if (!crear(g, G3D4_R_ALVO, a->larg, a->alt, 1, 0, 0)) { alvo_mot = "destino: el driver no creo el color"; return 0; }
        nuevo = 1;
    }
    if (nuevo || g->ver != *a->ver) {
        /* el contenido de la CPU: las filas del framebuffer por defecto van al revés (paso negativo) */
        int invertir = a->passo < 0;
        const uint32_t *base = invertir ? a->cor + (long)(a->alt - 1) * a->passo : a->cor;
        int p = invertir ? -a->passo : a->passo;
        if (!a->alfa) {
            uint32_t *t = aloca((size_t)a->larg * a->alt * 4);
            if (!t) return 0;
            for (int y = 0; y < a->alt; y++) for (int x = 0; x < a->larg; x++) t[(size_t)y * a->larg + x] = base[(size_t)y * p + x] | 0xFF000000u;
            int ok = subir(g, 0, 0, a->larg, a->alt, t, a->larg * 4, invertir);
            libera(t);
            if (!ok) { alvo_mot = "destino: no se pudo subir el color"; return 0; }
        } else if (!subir(g, 0, 0, a->larg, a->alt, base, p * 4, invertir)) { alvo_mot = "destino: no se pudo subir el color"; return 0; }
        g->ver = *a->ver;
    }
    if (a->zbits > 0 || a->estbits > 0) {
        s2_gres_t *z = a->gz;
        int est = a->estbits > 0 ? 1 : 0, zb = a->zbits == 16 ? 16 : 24;
        if (zb == 16 && est && G.z16e_nao) zb = 24;
        if (z->id && !res_ok(z)) memset(z, 0, sizeof *z);
        if (z->id && (z->l != a->larg || z->a != a->alt || z->zest != est)) sgl2_gpu_soltar(z);
        if (!z->id) {
            int ok = crear(z, G3D4_R_ZE, a->larg, a->alt, 1, zb, est);
            /* D491: las R6xx/R7xx solo tienen esténcil con el Z de 24 (DEPTH_8_24) y no admiten Z de 16 + esténcil (el EGL de
             * es20conf, un FBO con DEPTH_COMPONENT16 y STENCIL_INDEX8): se pide el de 24, como hace por dentro el driver de la
             * R500, y «estado» escala las unidades del desplazamiento de polígonos para que valgan lo de un Z de 16 */
            if (!ok && zb == 16 && est && G.estado > 0) {
                ok = crear(z, G3D4_R_ZE, a->larg, a->alt, 1, 24, est);
                if (ok) G.z16e_nao = 1;
            }
            if (!ok) { alvo_mot = zb == 16 ? (est ? "destino: el driver no creo el Z de 16 con estencil" : "destino: el driver no creo el Z de 16")
                                            : (est ? "destino: el driver no creo el Z de 24 con estencil" : "destino: el driver no creo el Z de 24");
                       return 0; }
            gpu3d_v4_limpar_t l = { 0, z->id, 6, { 0, 0, 0, 0 }, 0, 0x3FF00000u, 0 };
            l.alvo_cor = 0;
            /* el Z nuevo empieza limpio (un destino de color hace falta para limpiar: se usa el del dibujo) */
            l.alvo_cor = g->id;
            l.mascara = 2 | (est ? 4 : 0);
            if (op_v4(GPU3D_OP_V4_LIMPAR, &l) != 0) { alvo_mot = "destino: el driver no limpio el Z nuevo"; return 0; }
        }
    }
    return 1;
}

/* ------------------------------------------------------------ programas */
/* D490/D491: el formato de los sombreadores lo dice el driver en gpu3d_v4_caps_t.formato (G3D4_FMT_*, abi.h):
 *   - TGSI en texto (VirGL, D480) y el código de las R6xx/R7xx (D491, sgl_r600.c): cada etapa se traduce por separado
 *     y una sola vez (prog_gpu con traduzir);
 *   - el código de la R5xx (D490, sgl_r500.c): las dos etapas juntas, con los valores de los uniformes de ese dibujo
 *     (r5_variante, hasta R5_VARIANTES por programa).
 * prog_preparar hace ese despacho en cada dibujo y limpar_programa el del programa de las limpiezas parciales;
 * sesion_abrir no abre la GPU con un formato que no conoce. */
static int formato_conhecido(unsigned f) { return f == G3D4_FMT_TGSI || f == G3D4_FMT_R600 || f == G3D4_FMT_R500 || f == G3D4_FMT_INTEL || f == G3D4_FMT_GCN; }

/* una etapa en el formato del driver (TGSI o R600); n = bytes con el 0 final */
static int traduzir(const ri_prog_t *p, const int *gen, char *s, int max, char *erro, int max_erro)
{
    switch (G.caps.formato) {
    case G3D4_FMT_R600: return sgl_r600_gerar(p, gen, G.caps.formato_info, s, max, erro, max_erro);
    case G3D4_FMT_INTEL: return sgl_intel_gerar(p, gen, G.caps.formato_info, s, max, erro, max_erro);   /* D518 */
    case G3D4_FMT_GCN: return sgl_gcn_gerar(p, gen, G.caps.formato_info | G.gcn_sem, s, max, erro, max_erro);   /* D642 */
    case G3D4_FMT_TGSI: { int n = sgl_tgsi_gerar(p, gen, s, max, erro, max_erro); return n < 0 ? n : n + 1; }
    default: copia_texto(erro, "formato de programas sin traductor por etapas", (size_t)max_erro); return -1;
    }
}

static int prog_gpu(s2_prog_t *p)
{
    if (p->gslot && p->gepoca == G.epoca) return 1;
    if (p->gnao) return 0;
    static char vs[G3D4_TGSI_MAX], fs[G3D4_TGSI_MAX];
    int gen_vs[RI_MAX_ENT], gen_fs[RI_MAX_ENT];
    for (int i = 0; i < RI_MAX_ENT; i++) gen_vs[i] = gen_fs[i] = -1;
    for (int k = 0; k < p->nvary; k++) { int r = p->vary_ent[k]; gen_fs[r] = k; if (p->mapa_vary[r] >= 0) gen_vs[p->mapa_vary[r]] = k; }
    char erro[96];
    int nv = traduzir(p->pv, gen_vs, vs, (int)sizeof vs, erro, sizeof erro);
    int nf = nv >= 0 ? traduzir(p->pf, gen_fs, fs, (int)sizeof fs, erro, sizeof erro) : -1;
    if (nv < 0 || nf < 0) {
        p->gnao = 1;
        formatar_texto(p->gerro, sizeof p->gerro, "programa (%s): %s", nv < 0 ? "vertices" : "fragmentos", erro);
        return 0;
    }
    int slot = -1;
    for (int i = 0; i < SLOT_LIMPAR; i++) if (!G.slot_usado[i]) { slot = i; break; }
    if (slot < 0) { copia_texto(p->gerro, "programa: no queda hueco en la GPU", sizeof p->gerro); return 0; }
    gpu3d_v4_prog_t pr = { P32(vs), (unsigned)nv, P32(fs), (unsigned)nf };
    int r = op(GPU3D_OP_V4_PROGRAMA, (unsigned)slot, 0, 0, &pr);
    if (r < 0) { falhar("la GPU no respondio al crear un programa"); copia_texto(p->gerro, "la GPU dejo de responder", sizeof p->gerro); return 0; }
    if (r) { p->gnao = 1; copia_texto(p->gerro, "programa: el driver no lo acepto", sizeof p->gerro); return 0; }
    G.slot_usado[slot] = 1;
    p->gslot = slot + 1; p->gepoca = G.epoca;
    return 1;
}

static void r5_soltar_variantes(s2_prog_t *p);
void sgl2_gpu_prog_solto(s2_prog_t *p)
{
    if (p->gslot && p->gepoca == G.epoca && G.estado > 0) {
        op(GPU3D_OP_V4_PROGRAMA, (unsigned)(p->gslot - 1), 0, 0, 0);
        G.slot_usado[p->gslot - 1] = 0;
    }
    p->gslot = 0; p->gnao = 0; p->gerro[0] = 0;
    r5_soltar_variantes(p);
}

/* ------------------------------------------------------------ D490: programas de la R500
 * El programa se traduce (sgl_r500.c) en el primer dibujo, con los valores de los uniformes de ese momento: los bucles hasta
 * un uniforme se desenrollan para ese valor. Lo que decidió saltos o índices queda en «dep»; si esos uniformes cambian, se
 * traduce otra variante (hasta R5_VARIANTES por programa, la menos usada se va). Cada variante es un hueco de la GPU. */
#define R5_VARIANTES 4
#define R5_CHAVE     64
typedef struct {
    int usado, slot, uso, epoca;
    sgl_r5_prog_t t;
    int nchave; uint8_t cet[R5_CHAVE]; uint16_t creg[R5_CHAVE]; float cval[R5_CHAVE][4];
} r5_var_t;
typedef struct { r5_var_t v[R5_VARIANTES]; int relogio; } r5_cache_t;

static void r5_var_soltar(r5_var_t *v)
{
    if (v->usado && v->epoca == G.epoca && G.estado > 0 && v->slot >= 0) {
        op(GPU3D_OP_V4_PROGRAMA, (unsigned)v->slot, 0, 0, 0);
        G.slot_usado[v->slot] = 0;
    }
    sgl_r5_liberar(&v->t);
    memset(v, 0, sizeof *v);
}

static void r5_soltar_variantes(s2_prog_t *p)
{
    r5_cache_t *k = p->r5;
    if (!k) return;
    for (int i = 0; i < R5_VARIANTES; i++) r5_var_soltar(&k->v[i]);
    libera(k);
    p->r5 = NULL;
}

static void r5_motivo(const char *m)
{
    for (int i = 0; i < G.r5_nmot; i++) if (!compara_texto(G.r5_mot[i], m)) { G.r5_motn[i]++; return; }
    if (G.r5_nmot < 8) { copia_texto(G.r5_mot[G.r5_nmot], m, sizeof G.r5_mot[0]); G.r5_motn[G.r5_nmot++] = 1; }
}

static int r5_casa(const s2_prog_t *p, const r5_var_t *v)
{
    if (v->epoca != G.epoca || v->slot < 0) return 0;
    for (int i = 0; i < v->nchave; i++) if (memcmp(p->uni[v->cet[i]][v->creg[i]], v->cval[i], 16)) return 0;
    return 1;
}

static int slot_livre(void)
{
    for (int i = 0; i < SLOT_LIMPAR; i++) if (!G.slot_usado[i]) return i;
    return -1;
}

/* la variante de p para los uniformes de ahora (NULL: por la CPU) */
static r5_var_t *r5_variante(s2_prog_t *p)
{
    if (p->gnao) return NULL;
    if (!p->r5) { p->r5 = aloca_zerado(sizeof(r5_cache_t)); if (!p->r5) return NULL; }
    r5_cache_t *k = p->r5;
    k->relogio++;
    for (int i = 0; i < R5_VARIANTES; i++) if (k->v[i].usado && r5_casa(p, &k->v[i])) { k->v[i].uso = k->relogio; return &k->v[i]; }
    /* traducir otra */
    int livre = -1;
    for (int i = 0; i < R5_VARIANTES && livre < 0; i++) if (!k->v[i].usado) livre = i;
    if (livre < 0) {
        livre = 0;
        for (int i = 1; i < R5_VARIANTES; i++) if (k->v[i].uso < k->v[livre].uso) livre = i;
        r5_var_soltar(&k->v[livre]);
    }
    r5_var_t *v = &k->v[livre];
    sgl_r5_entrada_t e = { p->pv, p->pf, p->mapa_vary, p->vary_ent, p->nvary, (const float (*)[4])p->uni[0], (const float (*)[4])p->uni[1], G.r5_opcoes };
    if (!sgl_r5_traduzir(&e, &v->t)) { r5_motivo(v->t.motivo); memset(v, 0, sizeof *v); p->gnao = 1; return NULL; }
    G.r5_trad++;
    /* la llave: los registros de uniformes que decidieron */
    v->nchave = 0;
    for (int et = 0; et < 2; et++) {
        int nuni = et ? p->pf->nuni : p->pv->nuni;
        for (int r = 0; r < nuni; r++) {
            if (!((v->t.dep[et][(r & 255) >> 5] >> (r & 31)) & 1u)) continue;
            if (v->nchave >= R5_CHAVE) { r5_motivo("demasiados uniformes deciden saltos"); sgl_r5_liberar(&v->t); memset(v, 0, sizeof *v); p->gnao = 1; return NULL; }
            v->cet[v->nchave] = (uint8_t)et; v->creg[v->nchave] = (uint16_t)r;
            memcpy(v->cval[v->nchave], p->uni[et][r], 16);
            v->nchave++;
        }
    }
    if (v->nchave) G.r5_var++;
    int slot = slot_livre();
    if (slot < 0) { sgl_r5_liberar(&v->t); memset(v, 0, sizeof *v); return NULL; }
    gpu3d_v4_prog_t pr = { P32(v->t.vs), (unsigned)v->t.nvs, P32(v->t.fs), (unsigned)v->t.nfs };
    int r = op(GPU3D_OP_V4_PROGRAMA, (unsigned)slot, 0, 0, &pr);
    if (r < 0) { falhar("programa"); sgl_r5_liberar(&v->t); memset(v, 0, sizeof *v); return NULL; }
    if (r) { r5_motivo("el driver no acepto el programa"); sgl_r5_liberar(&v->t); memset(v, 0, sizeof *v); p->gnao = 1; return NULL; }
    G.slot_usado[slot] = 1;
    v->usado = 1; v->slot = slot; v->uso = k->relogio; v->epoca = G.epoca;
    return v;
}

/* D490/D491: el programa de p para este dibujo en el formato del driver (ver «programas»); 0: el dibujo va por la CPU.
 * Con la R500, *rv = la variante para los uniformes de ahora. */
static int prog_preparar(const sgl2_ctx_t *c, s2_prog_t *p, r5_var_t **rv)
{
    *rv = NULL;
    (void)c;
    if (!G_R500) return prog_gpu(p) ? 1 : cpu(p->gerro[0] ? p->gerro : "programa que no se pudo poner en la GPU");
    /* D490: lo que la R500 no hace (o la autoprueba vio mal), directamente por la CPU */
    int cte = 0;
    for (int i = 0; i < 2; i++) {
        GLenum fs = c->b_src[i], fd = c->b_dst[i];
        if (fs == GL_CONSTANT_COLOR || fs == GL_ONE_MINUS_CONSTANT_COLOR || fs == GL_CONSTANT_ALPHA || fs == GL_ONE_MINUS_CONSTANT_ALPHA ||
            fd == GL_CONSTANT_COLOR || fd == GL_ONE_MINUS_CONSTANT_COLOR || fd == GL_CONSTANT_ALPHA || fd == GL_ONE_MINUS_CONSTANT_ALPHA) cte = 1;
    }
    if (c->off_on) return cpu("R500: desplazamiento de poligonos");
    if (c->blend_on && cte) return cpu("R500: mezcla con color constante");
    if ((G.r5_sem & R5S_EST) && c->est_on) return cpu("R500: estencil (apagado por la autoprueba)");
    if ((G.r5_sem & R5S_FBO) && c->fbo_ligado) return cpu("R500: FBO (apagado por la autoprueba)");
    *rv = r5_variante(p);
    if (!*rv) return cpu(p->gnao ? "R500: programa sin traducir (ver programas por la CPU)" : "R500: no queda hueco para el programa");
    return 1;
}

/* las constantes de las dos etapas de un dibujo (los uniformes que usa, los inmediatos y la ventana para gl_FragCoord) */
static void r5_vista(const sgl2_ctx_t *c, float vp[8])
{
    vp[0] = (float)c->vp[2] * 0.5f; vp[1] = (float)c->vp[3] * 0.5f; vp[2] = (c->z_longe - c->z_perto) * 0.5f; vp[3] = 0;
    vp[4] = (float)c->vp[0] + vp[0]; vp[5] = (float)c->vp[1] + vp[1]; vp[6] = (c->z_longe + c->z_perto) * 0.5f; vp[7] = 0;
}

/* D490: con SGL2_FONTES=fichero en el entorno, cada programa enlazado añade sus dos fuentes al fichero (el corpus de
 * tests/sgl/es20_r500.c: es20conf, es20demo, es20ext, glmark2...). En el PC y en el SaguiOS. */
static void volcar_fontes(s2_prog_t *p)
{
    sgl2_ctx_t *c = sgl2_C;
    if (!c) return;
    const char *fn;
#ifdef SGL_ANFITRIAO
    fn = getenv("SGL2_FONTES");
#else
    fn = obter_env("SGL2_FONTES");
#endif
    if (!fn || !fn[0]) return;
    s2_shader_t *vs = p->vs < (GLuint)c->nobj && c->obj_tipo[p->vs] == 1 ? c->obj[p->vs] : NULL;
    s2_shader_t *fs = p->fs < (GLuint)c->nobj && c->obj_tipo[p->fs] == 1 ? c->obj[p->fs] : NULL;
    if (!vs || !fs || !vs->fonte || !fs->fonte) return;
#ifdef SGL_ANFITRIAO
    FILE *f = fopen(fn, "ab");
    if (!f) return;
    fputs("; VS\n", f); fwrite(vs->fonte, 1, (size_t)vs->nfonte, f);
    fputs("\n; FS\n", f); fwrite(fs->fonte, 1, (size_t)fs->nfonte, f);
    fputs("\n; FIN\n", f);
    fclose(f);
#else
    int fd = abrir(fn, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_ACRESCENTAR);
    if (fd < 0) return;
    escrever_tudo(fd, "; VS\n", 5); escrever_tudo(fd, vs->fonte, (unsigned)vs->nfonte);
    escrever_tudo(fd, "\n; FS\n", 6); escrever_tudo(fd, fs->fonte, (unsigned)fs->nfonte);
    escrever_tudo(fd, "\n; FIN\n", 7);
    fechar(fd);
#endif
}

#ifdef SGL_ANFITRIAO
/* D491: el simulador de las R6xx/R7xx de las pruebas del PC (tests/sgl/r600_sim.c); no está en la libsgl */
void sgl_r600_sim_programa(s2_prog_t *p, const char *fichero) __attribute__((weak));
/* D518: el simulador de las EU de Intel (tests/sgl/intel_sim.c) */
void sgl_intel_sim_programa(s2_prog_t *p, const char *fichero) __attribute__((weak));
/* D642: el simulador de GCN 3 (tests/sgl/gcn_sim.c) */
void sgl_gcn_sim_programa(s2_prog_t *p, const char *fichero) __attribute__((weak));
#endif

void sgl2_gpu_prog_ligado(s2_prog_t *p)
{
    volcar_fontes(p);
#ifdef SGL_ANFITRIAO
    /* D491: con SGL2_R600=fichero, cada programa se traduce para las R6xx/R7xx y se compara con la CPU en el simulador */
    const char *fr = getenv("SGL2_R600");
    if (fr && sgl_r600_sim_programa) sgl_r600_sim_programa(p, fr);
    /* D518: con SGL2_INTEL=fichero, lo mismo para las EU de Intel (Gen9 y Gen12) */
    const char *fi = getenv("SGL2_INTEL");
    if (fi && sgl_intel_sim_programa) sgl_intel_sim_programa(p, fi);
    /* D642: con SGL2_GCN=fichero, lo mismo para la ISA de GCN 3 (Carrizo) */
    const char *fg = getenv("SGL2_GCN");
    if (fg && sgl_gcn_sim_programa) sgl_gcn_sim_programa(p, fg);
    /* pruebas del PC: con SGL2_TGSI=fichero se traduce cada programa al enlazar y se añade su TGSI al fichero;
     * si no se traduce, una línea «; ERROR» (la prueba h480 lo cuenta) */
    const char *fn = getenv("SGL2_TGSI");
    if (!fn) return;
    static char vs[G3D4_TGSI_MAX], fs[G3D4_TGSI_MAX];
    int gen_vs[RI_MAX_ENT], gen_fs[RI_MAX_ENT];
    for (int i = 0; i < RI_MAX_ENT; i++) gen_vs[i] = gen_fs[i] = -1;
    for (int k = 0; k < p->nvary; k++) { int r = p->vary_ent[k]; gen_fs[r] = k; if (p->mapa_vary[r] >= 0) gen_vs[p->mapa_vary[r]] = k; }
    char erro[96] = "";
    int nv = sgl_tgsi_gerar(p->pv, gen_vs, vs, (int)sizeof vs, erro, sizeof erro);
    int nf = nv >= 0 ? sgl_tgsi_gerar(p->pf, gen_fs, fs, (int)sizeof fs, erro, sizeof erro) : -1;
    FILE *f = fopen(fn, "a");
    if (!f) return;
    if (nv < 0 || nf < 0) fprintf(f, "; ERROR %s\n", erro);
    else fprintf(f, "; PROGRAMA\n%s; FRAGMENTOS\n%s; FIN\n", vs, fs);
    fclose(f);
#endif
}

/* ------------------------------------------------------------ la sesión con el kernel */
static const char *VS_LIMPAR = "VERT\nDCL IN[0]\nDCL OUT[0], POSITION\n  0: MOV OUT[0], IN[0]\n  1: END\n";
static const char *FS_LIMPAR = "FRAG\nPROPERTY FS_COLOR0_WRITES_ALL_CBUFS 1\nDCL OUT[0], COLOR\nDCL CONST[0]\n  0: MOV OUT[0], CONST[0]\n  1: END\n";

static int sesion_abrir(void);
static int autoprova(void);

/* D490/D491: el programa de las limpiezas parciales (posición = atributo 0; color = uniforme 0 de fragmentos) en el
 * formato del driver. Con TGSI se manda el texto de arriba (VS_LIMPAR, FS_LIMPAR: lo que llega a VirGL desde D480);
 * para los demás formatos, el mismo programa en GLSL pasa por el compilador a la RI (una vez por proceso) y de ahí por
 * el traductor de ese formato, como cualquier otro programa. Para R600 sale palabra a palabra lo mismo que la RI
 * hecha a mano que usaba D491 (comprobado en las R6xx y R7xx al unificar). */
static const char *VS_LIMPAR_GLSL = "attribute vec4 p; void main() { gl_Position = p; }\n";
static const char *FS_LIMPAR_GLSL = "precision mediump float; uniform vec4 c; void main() { gl_FragColor = c; }\n";
static ri_prog_t *limpar_ri[2];

static int limpar_compilar(void)
{
    char e[128];
    if (!limpar_ri[0]) limpar_ri[0] = sgl_glsl_compilar(VS_LIMPAR_GLSL, (int)tam_texto(VS_LIMPAR_GLSL), 0, e, sizeof e);
    if (!limpar_ri[1]) limpar_ri[1] = sgl_glsl_compilar(FS_LIMPAR_GLSL, (int)tam_texto(FS_LIMPAR_GLSL), 1, e, sizeof e);
    return limpar_ri[0] && limpar_ri[1];
}

static int limpar_programa(gpu3d_v4_prog_t *pr)
{
    if (G.caps.formato == G3D4_FMT_TGSI) return 1;
    if (!limpar_compilar()) return 0;
    if (G_R500) {
        /* D490: las dos etapas juntas; sus constantes se rellenan en cada limpieza (sgl2_gpu_limpar) */
        int mapa[RI_MAX_ENT], vent[1] = { 0 };
        for (int i = 0; i < RI_MAX_ENT; i++) mapa[i] = -1;
        sgl_r5_liberar(&G.r5_limpar);
        sgl_r5_entrada_t en = { limpar_ri[0], limpar_ri[1], mapa, vent, 0, NULL, NULL, 0 };
        if (!sgl_r5_traduzir(&en, &G.r5_limpar)) return 0;
        *pr = (gpu3d_v4_prog_t){ P32(G.r5_limpar.vs), (unsigned)G.r5_limpar.nvs, P32(G.r5_limpar.fs), (unsigned)G.r5_limpar.nfs };
        return 1;
    }
    /* D491 (y cualquier formato con traductor por etapas): sin varyings */
    static char bv[4096], bf[4096];   /* D518: los de Intel ocupan más (16 bytes por instrucción) */
    int gen[RI_MAX_ENT];
    for (int i = 0; i < RI_MAX_ENT; i++) gen[i] = -1;
    char erro[96];
    int nv = traduzir(limpar_ri[0], gen, bv, (int)sizeof bv, erro, sizeof erro);
    int nf = nv > 0 ? traduzir(limpar_ri[1], gen, bf, (int)sizeof bf, erro, sizeof erro) : -1;
    if (nv <= 0 || nf <= 0) return 0;
    *pr = (gpu3d_v4_prog_t){ P32(bv), (unsigned)nv, P32(bf), (unsigned)nf };
    return 1;
}

static int gpu_pronta(sgl2_ctx_t *c)
{
    (void)c;
    if (G.estado < 0 || G.modo == 0) return 0;
    if (G.estado == 0 && (sgl_gpu_ativa() || !sesion_abrir())) return 0;
    return G.estado > 0;
}

static int sesion_abrir(void)
{
    if (G.estado != 0) return G.estado > 0;
#if G_TEM_KERNEL
    if (env_zero("SAGUI_GL_V4")) { G.estado = -1; return 0; }
#else
    if (!sgl2_op_anfitriao) { G.estado = -1; return 0; }
#endif
    if (op(GPU3D_OP_ABRIR, 8, 8, 16, 0) != 0) { G.estado = -1; return 0; }
    gpu3d_v4_caps_t k;
    memset(&k, 0, sizeof k);
    /* D490/D491: un formato de programas que esta libsgl no sabe traducir = no hay GPU (nunca mandarle TGSI) */
    if (op(GPU3D_OP_V4_CAPS, 0, 0, 0, &k) != 0 || !(k.bits & G3D4_C_V4) || !formato_conhecido(k.formato)) { op(GPU3D_OP_FECHAR, 0, 0, 0, 0); G.estado = -1; return 0; }
    G.caps = k;
    G.estado = 1; G.epoca++;
    memset(G.id_usado, 0, sizeof G.id_usado); memset(G.slot_usado, 0, sizeof G.slot_usado);
    G.id_usado[0] = G.id_usado[ID_NEGRO2D] = G.id_usado[ID_NEGROCUBO] = 1;
    /* una textura negra opaca de 1x1 para las incompletas (2D y cubo) y el programa de las limpiezas parciales */
    static const uint32_t negro = 0xFF000000u;
    gpu3d_v4_rec_t r2 = { ID_NEGRO2D, G3D4_R_TEX2D, 1, 1, 1, 0, 0, 0 }, rc = { ID_NEGROCUBO, G3D4_R_CUBO, 1, 1, 1, 0, 0, 0 };
    int ok = op(GPU3D_OP_V4_RECURSO, 0, 0, 0, &r2) == 0 && op(GPU3D_OP_V4_RECURSO, 0, 0, 0, &rc) == 0;
    for (int f = 0; ok && f < 7; f++) {
        gpu3d_v4_subir_t s = { f == 0 ? ID_NEGRO2D : ID_NEGROCUBO, 0, f ? (unsigned)(f - 1) : 0, 0, 0, 1, 1, P32(&negro), 4, 0 };
        ok = op(GPU3D_OP_V4_SUBIR, 0, 0, 0, &s) == 0;
    }
    gpu3d_v4_prog_t pr = { P32(VS_LIMPAR), (unsigned)tam_texto(VS_LIMPAR) + 1, P32(FS_LIMPAR), (unsigned)tam_texto(FS_LIMPAR) + 1 };
    if (ok) ok = limpar_programa(&pr);   /* D490/D491: el mismo programa, en el formato del driver */
    if (ok) ok = op(GPU3D_OP_V4_PROGRAMA, SLOT_LIMPAR, 0, 0, &pr) == 0;
    if (!ok) { G.estado = 1; falhar("sesion"); return 0; }
    G.slot_usado[SLOT_LIMPAR] = 1;
    if (G.modo == 1 && !G.provado) {
        G.provado = 1;
        G.provando = 1;
        int bien = autoprova();
        G.provando = 0;
        if (!bien) { falhar("autoprueba"); return 0; }
    }
    return 1;
}

void sgl2_gpu_ctx_novo(sgl2_ctx_t *c) { (void)c; G.ctxs++; }
void sgl2_gpu_ctx_livre(sgl2_ctx_t *c)
{
    (void)c;
    if (--G.ctxs <= 0) {
        G.ctxs = 0;
        if (G.estado > 0) {
            motivos_anotar();
            op(GPU3D_OP_FECHAR, 0, 0, 0, 0);
            G.estado = 0; G.epoca++;
            memset(G.id_usado, 0, sizeof G.id_usado); memset(G.slot_usado, 0, sizeof G.slot_usado);
        }
    }
}

/* ------------------------------------------------------------ lo pendiente de la GPU */
static int ler_destino(s2_gres_t *g, uint32_t *cor, int passo_px, int larg, int alt, int alfa)
{
    gpu3d_v4_ler_t r;
    memset(&r, 0, sizeof r);
    r.rec = g->id; r.larg = (unsigned)larg; r.alt = (unsigned)alt;
    if (alfa) {
        r.dest = P32(cor); r.passo = passo_px * 4;
        return op_v4(GPU3D_OP_V4_LER, &r) == 0;
    }
    /* sin alfa en el destino: se conserva el byte alto que tenía */
    uint32_t *t = aloca((size_t)larg * alt * 4);
    if (!t) return 0;
    r.dest = P32(t); r.passo = larg * 4;
    int ok = op_v4(GPU3D_OP_V4_LER, &r) == 0;
    if (ok) for (int y = 0; y < alt; y++) {
        uint32_t *d = cor + (long)y * passo_px; const uint32_t *o = t + (size_t)y * larg;
        for (int x = 0; x < larg; x++) d[x] = (d[x] & 0xFF000000u) | (o[x] & 0x00FFFFFFu);
    }
    libera(t);
    return ok;
}

void sgl2_gpu_sincronizar(sgl2_ctx_t *c)
{
    if (!c || !c->gpu_pend) return;
    c->gpu_pend = 0;
    if (G.estado <= 0) return;
    if (c->gdef.sujo && res_ok(&c->gdef)) {
        uint32_t *px; int l, h;
        c->gdef.sujo = 0;
        if (c->base && sgl_destino(c->base, &px, &l, &h) && l == c->gdef.l && h == c->gdef.a)
            if (!ler_destino(&c->gdef, px + (size_t)(h - 1) * l, -l, l, h, 0)) return;
    }
    for (int i = 0; i < c->ntex; i++) {
        s2_tex_t *t = c->tex[i];
        if (!t || !t->g.sujo || !res_ok(&t->g)) continue;
        t->g.sujo = 0;
        s2_nivel_t *n = &t->niv[0][0];
        if (n->px && n->larg == t->g.l && n->alt == t->g.a && !ler_destino(&t->g, n->px, n->larg, n->larg, n->alt, n->fmt == GL_RGBA)) return;
    }
    for (int i = 0; i < c->nrb; i++) {
        s2_rb_t *r = c->rb[i];
        if (!r || !r->g.sujo || !res_ok(&r->g)) continue;
        r->g.sujo = 0;
        if (r->cor && r->larg == r->g.l && r->alt == r->g.a &&
            !ler_destino(&r->g, r->cor, r->larg, r->larg, r->alt, r->fmt != GL_RGB565 && r->fmt != GL_RGB8_OES)) return;
    }
}
void sgl2_gpu_sincronizar_atual(void) { if (sgl2_C) sgl2_gpu_sincronizar(sgl2_C); }

/* ------------------------------------------------------------ el estado de ES 2.0 -> el de v4 */
static unsigned fator(GLenum f)
{
    switch (f) {
    case GL_ZERO: return 0; case GL_ONE: return 1; case GL_SRC_COLOR: return 2; case GL_ONE_MINUS_SRC_COLOR: return 3;
    case GL_DST_COLOR: return 4; case GL_ONE_MINUS_DST_COLOR: return 5; case GL_SRC_ALPHA: return 6; case GL_ONE_MINUS_SRC_ALPHA: return 7;
    case GL_DST_ALPHA: return 8; case GL_ONE_MINUS_DST_ALPHA: return 9; case GL_CONSTANT_COLOR: return 10; case GL_ONE_MINUS_CONSTANT_COLOR: return 11;
    case GL_CONSTANT_ALPHA: return 12; case GL_ONE_MINUS_CONSTANT_ALPHA: return 13; case GL_SRC_ALPHA_SATURATE: return 14;
    }
    return 1;
}
static unsigned ecuacion(GLenum e) { return e == GL_FUNC_SUBTRACT ? 1u : e == GL_FUNC_REVERSE_SUBTRACT ? 2u : 0u; }
static unsigned func(GLenum f) { return f >= 0x200 && f <= 0x207 ? (unsigned)(f - 0x200) : 7u; }
static unsigned opest(GLenum o)
{
    switch (o) {
    case GL_KEEP: return 0; case GL_ZERO: return 1; case GL_REPLACE: return 2; case GL_INCR: return 3; case GL_DECR: return 4;
    case GL_INCR_WRAP: return 5; case GL_DECR_WRAP: return 6; case GL_INVERT: return 7;
    }
    return 0;
}

static void estado(sgl2_ctx_t *c, const s2_alvo_t *a, gpu3d_v4_estado_t *e)
{
    memset(e, 0, sizeof *e);
    e->mez_on = (unsigned)c->blend_on;
    e->eq_rgb = ecuacion(c->b_eq[0]); e->eq_a = ecuacion(c->b_eq[1]);
    e->src_rgb = fator(c->b_src[0]); e->dst_rgb = fator(c->b_dst[0]); e->src_a = fator(c->b_src[1]); e->dst_a = fator(c->b_dst[1]);
    for (int i = 0; i < 4; i++) e->cor_mez[i] = fb(c->b_cor[i]);
    e->masc_cor = (c->masc_cor[0] ? 1u : 0u) | (c->masc_cor[1] ? 2u : 0u) | (c->masc_cor[2] ? 4u : 0u) | (c->masc_cor[3] && a->alfa ? 8u : 0u);
    int tem_z = a->z != NULL && (a->zbits > 0 || a->estbits > 0), tem_est = a->est != NULL && a->estbits > 0;
    e->z_on = (unsigned)(c->z_on && tem_z); e->z_func = func(c->z_func); e->z_escrita = (unsigned)(c->masc_z != 0);
    e->est_on = (unsigned)(c->est_on && tem_est);
    for (int i = 0; i < 2; i++) {
        e->est[i].func = func(c->est[i].func); e->est[i].ref = (unsigned)c->est[i].ref & 0xFFu;
        e->est[i].masc_v = c->est[i].masc_v & 0xFFu; e->est[i].masc_e = c->est[i].masc_e & 0xFFu;
        e->est[i].falha = opest(c->est[i].falha); e->est[i].zfalha = opest(c->est[i].zfalha); e->est[i].zpassa = opest(c->est[i].zpassa);
    }
    e->cull = c->cull_on ? (c->cull_face == GL_FRONT ? 1u : c->cull_face == GL_BACK ? 2u : 3u) : 0u;
    e->frente_ccw = (c->frente == GL_CCW) ^ (G.inv_frente != 0);
    e->off_on = (unsigned)c->off_on; e->off_fator = fb(c->off_fator); e->off_unid = fb(c->off_unid);
    /* un Z de 16 que en la GPU es de 24 (alvo_gpu): la unidad de ES 2.0 es la de 16 bits, 256 de las de 24 */
    if (tem_z && a->zbits == 16 && a->gz && a->gz->id && a->gz->zbits == 24) e->off_unid = fb(c->off_unid * 256.0f);
    e->tij_on = (unsigned)c->tij_on;
    for (int i = 0; i < 4; i++) { e->tij[i] = c->tij[i]; e->vp[i] = c->vp[i]; }
    e->z_escala = fb((c->z_longe - c->z_perto) * 0.5f); e->z_trasl = fb((c->z_longe + c->z_perto) * 0.5f);
}

static void amostra(const s2_tex_t *t, gpu3d_v4_amostra_t *s)
{
    GLenum m = t->min_f;
    s->min_img = (m == GL_LINEAR || m == GL_LINEAR_MIPMAP_NEAREST || m == GL_LINEAR_MIPMAP_LINEAR) ? 1 : 0;
    s->min_mip = (m == GL_NEAREST || m == GL_LINEAR) ? 0 : (m == GL_NEAREST_MIPMAP_NEAREST || m == GL_LINEAR_MIPMAP_NEAREST) ? 1 : 2;
    s->mag_img = t->mag_f == GL_LINEAR;
    s->wrap_s = t->wrap_s == GL_CLAMP_TO_EDGE ? 1u : t->wrap_s == GL_MIRRORED_REPEAT ? 2u : 0u;
    s->wrap_t = t->wrap_t == GL_CLAMP_TO_EDGE ? 1u : t->wrap_t == GL_MIRRORED_REPEAT ? 2u : 0u;
}

static int ler_indice(const void *idx, GLenum tipo, int i)
{
    if (tipo == GL_UNSIGNED_BYTE) return ((const uint8_t *)idx)[i];
    if (tipo == GL_UNSIGNED_SHORT) { uint16_t v; memcpy(&v, (const uint8_t *)idx + 2 * i, 2); return v; }
    uint32_t v; memcpy(&v, (const uint8_t *)idx + 4 * i, 4); return v > 0x7FFFFFFFu ? 0x7FFFFFFF : (int)v;
}

/* D639b: el instanciado por la GPU (un dibujo normal por instancia) queda APAGADO de serie: con VirGL cada dibujo cuesta unos
 * 0,7 ms y la CPU hace 10000 cubos en 60 ms, así que partir el dibujo es ~100 veces más lento (ver docs/saguigl2.md). */
int sgl2_inst_gpu = 0;
void sgl2_gpu_inst_modo(int on) { sgl2_inst_gpu = on; }

/* ------------------------------------------------------------ dibujar */
int sgl2_gpu_desenhar(sgl2_ctx_t *c, GLenum modo, GLint primeiro, GLsizei n, GLenum tipo_idx, const void *idx)
{
    if (modo != GL_TRIANGLES && modo != GL_TRIANGLE_STRIP && modo != GL_TRIANGLE_FAN) {
        if (G.estado > 0 && G.modo) cpu("puntos o lineas (la GPU solo hace triangulos)");
        return 0;
    }
    if (!gpu_pronta(c)) return 0;
    s2_prog_t *p = NULL;
    if (c->prog_uso && (int)c->prog_uso < c->nobj && c->obj_tipo[c->prog_uso] == 2) p = c->obj[c->prog_uso];
    if (!p || !p->ligado) return cpu("sin programa enlazado");
    if (p->pv->nent > G3D4_ATRIBS || p->pv->namost > G3D4_AMOSTRAS || p->pf->namost > G3D4_AMOSTRAS) return cpu("programa con demasiados atributos o samplers");
    r5_var_t *rv = NULL;
    if (n < 3) return cpu("menos de 3 vertices");
    if (!prog_preparar(c, p, &rv)) return 0;    /* prog_preparar ya lo contó */
    s2_alvo_t a;
    if (!sgl2_alvo_x(c, &a, 1)) return cpu("destino incompleto");
    if (!a.gpu_ok) return cpu("destino: textura de profundidad, nivel > 0 o cara de cubo");
    if (a.larg < 1 || a.alt < 1 || a.larg > (int)G.caps.max_lado || a.alt > (int)G.caps.max_lado) return cpu("destino mas grande que el maximo de la GPU");
    if ((c->est_on && a.estbits > 0 && !(G.caps.bits & G3D4_C_ESTENCIL))) return cpu("estencil sin soporte en el driver");
    if (a.estbits > 0 && !(G.caps.bits & G3D4_C_ESTENCIL)) a.estbits = 0, a.est = NULL;
    sgl2_uniformes_subir(p);

    /* índices y el rango de vértices que usan */
    const void *ip = idx;
    int tam_i = tipo_idx == GL_UNSIGNED_BYTE ? 1 : tipo_idx == GL_UNSIGNED_SHORT ? 2 : 4;
    if (tipo_idx && c->buf_elem) {
        s2_buf_t *b = sgl2_buf(c->buf_elem);
        if (!b || !b->dados || (unsigned long)idx + (size_t)n * tam_i > (size_t)b->tam) return cpu("indices fuera de su bufer");
        ip = b->dados + (unsigned long)idx;
    }
    if (tipo_idx && !ip) return cpu("indices sin datos");
    int base = primeiro, nverts = n, tipo_gpu = 0;
    void *ind = NULL;
    if (tipo_idx) {
        int mn = 0x7FFFFFFF, mx = -1;
        for (int i = 0; i < n; i++) { int k = ler_indice(ip, tipo_idx, i); if (k < mn) mn = k; if (k > mx) mx = k; }
        if ((long)mx - mn + 1 > (long)n * 4 + 4096 || mx - mn + 1 > 1 << 20) return cpu("indices dispersos");
        base = mn; nverts = mx - mn + 1;
        tipo_gpu = nverts <= 65536 ? 2 : 4;
        ind = aloca((size_t)n * tipo_gpu);
        if (!ind) return cpu("sin memoria");
        for (int i = 0; i < n; i++) {
            int k = ler_indice(ip, tipo_idx, i) - mn;
            if (tipo_gpu == 2) ((uint16_t *)ind)[i] = (uint16_t)k; else ((uint32_t *)ind)[i] = (uint32_t)k;
        }
    }

    /* atributos: los de la CPU si ya son floats con paso de 4 bytes, si no convertidos */
    gpu3d_v4_des_t *d = aloca_zerado(sizeof *d);
    float *conv[G3D4_ATRIBS];
    memset(conv, 0, sizeof conv);
    int fallo = !d;
    const char *mot = "sin memoria";
    if (!fallo) {
        at_fonte_t at[S2_MAX_ATRIB];
        sgl2_at_preparar(c, at);
        ri_prog_t *pv = p->pv;
        unsigned total = (unsigned)n * (unsigned)tipo_gpu;
        d->natrib = (unsigned)pv->nent;
        for (int r = 0; r < pv->nent && !fallo; r++) {
            v4_atrib_t *x = &d->at[r];
            int loc = p->atr_loc[r];
            const at_fonte_t *f = loc >= 0 ? &at[loc] : NULL;
            if (!f || !f->ptr || f->div > 0) {
                const float *v = f ? f->atual : NULL;
                float k[4] = { 0, 0, 0, 1 };
                if (v) memcpy(k, v, 16);
                if (f && f->ptr) sgl2_at_ler(f, 0, k);   /* D639b: atributo con divisor = valor constante de esta instancia */
                x->ativo = 0;
                for (int q = 0; q < 4; q++) x->cte[q] = fb(k[q]);
                continue;
            }
            x->ativo = 1;
            if (f->tipo == GL_FLOAT && (f->passo & 3) == 0 && (((unsigned long)f->ptr) & 3) == 0 &&
                (!f->lim || f->ptr + (size_t)(base + nverts - 1) * f->passo + f->tam * 4 <= f->lim)) {
                x->comps = (unsigned)f->tam; x->passo = (unsigned)f->passo; x->dados = P32(f->ptr + (size_t)base * f->passo);
            } else {
                conv[r] = aloca((size_t)nverts * 4 * sizeof(float));
                if (!conv[r]) { fallo = 1; break; }
                for (int v = 0; v < nverts; v++) sgl2_at_ler(f, base + v, conv[r] + (size_t)v * 4);
                x->comps = 4; x->passo = 16; x->dados = P32(conv[r]);
            }
            total += (unsigned)nverts * x->comps * 4;
        }
        if (!fallo && total > G.caps.max_bytes) { fallo = 1; mot = "demasiados bytes de vertices e indices para un dibujo"; }
    }
    int hecho = 0;
    if (!fallo) {
        /* texturas de cada etapa: las de ES 2.0 o un negro si están incompletas */
        for (int et = 0; et < 2 && !fallo; et++) {
            ri_prog_t *q = et ? p->pf : p->pv;
            d->namostras[et] = (unsigned)q->namost;
            for (int i = 0; i < q->namost; i++) {
                int k = q->amost_tipo[i] == RI_TEX_CUBO;
                int un = p->amost[et][i];
                GLuint id = c->un_tex[k][un];
                s2_tex_t *t = id ? sgl2_tex(id) : &c->tex0[k];
                gpu3d_v4_amostra_t *s = &d->am[et][i];
                uint32_t rec = t ? tex_gpu(t) : 0;
                if (!rec && (G.estado <= 0 || (t && sgl2_tex_completa(t)))) {   /* completa y no cabe: la CPU */
                    fallo = 1; mot = G.estado <= 0 ? "la GPU dejo de responder" : tex_mot; break;
                }
                if (!rec) { s->rec = k ? ID_NEGROCUBO : ID_NEGRO2D; s->wrap_s = s->wrap_t = 1; }
                else { s->rec = rec; amostra(t, s); }
            }
        }
        if (!fallo && !alvo_gpu(c, &a)) { fallo = 1; mot = G.estado <= 0 ? "la GPU dejo de responder" : alvo_mot; }
        if (!fallo) {
            d->programa = rv ? (unsigned)rv->slot : (unsigned)(p->gslot - 1);
            d->modo = modo == GL_TRIANGLES ? G3D4_PRIM_TRIANGULOS : modo == GL_TRIANGLE_STRIP ? G3D4_PRIM_TIRA : G3D4_PRIM_LEQUE;
            d->nverts = (unsigned)nverts; d->n = (unsigned)n; d->tipo_ind = (unsigned)tipo_gpu; d->indices = P32(ind);
            d->alvo_cor = a.g->id; d->alvo_ze = (a.zbits > 0 || a.estbits > 0) ? a.gz->id : 0;
            d->unif[0] = P32(p->uni[0]); d->nunif[0] = (unsigned)p->pv->nuni;
            d->unif[1] = P32(p->uni[1]); d->nunif[1] = (unsigned)p->pf->nuni;
            static float k5[2][G3D4_R5_CONSTS][4];
            if (rv) {
                /* D490: los vectores de constantes que espera el código de la R500 */
                float vp[8];
                r5_vista(c, vp);
                sgl_r5_constantes(&rv->t, 0, (const float (*)[4])p->uni[0], p->pv->nuni, vp, k5[0]);
                sgl_r5_constantes(&rv->t, 1, (const float (*)[4])p->uni[1], p->pf->nuni, vp, k5[1]);
                d->unif[0] = P32(k5[0]); d->nunif[0] = (unsigned)rv->t.nk[0];
                d->unif[1] = P32(k5[1]); d->nunif[1] = (unsigned)rv->t.nk[1];
            }
            estado(c, &a, &d->e);
            int r = op_v4(GPU3D_OP_V4_DESENHAR, d);
            if (r == 0) {
                hecho = 1;
                a.g->sujo = 1; c->gpu_pend = 1;
                G.n_des++;
            } else mot = r < 0 ? "la GPU dejo de responder" : "el driver no hizo el dibujo";
        }
    }
    if (!hecho) cpu(mot);
    for (int i = 0; i < G3D4_ATRIBS; i++) if (conv[i]) libera(conv[i]);
    if (d) libera(d);
    if (ind) libera(ind);
    return hecho;
}

/* ------------------------------------------------------------ limpiar */
int sgl2_gpu_limpar(sgl2_ctx_t *c, GLbitfield m)
{
    if (!gpu_pronta(c)) return 0;
    s2_alvo_t a;
    if (!sgl2_alvo_x(c, &a, 1)) { motivo("limpieza: destino incompleto"); return 0; }
    if (!a.gpu_ok) { motivo("limpieza: destino fuera de la GPU (Z en textura, nivel > 0, cara)"); return 0; }
    if (a.larg < 1 || a.alt < 1 || a.larg > (int)G.caps.max_lado || a.alt > (int)G.caps.max_lado) { motivo("limpieza: destino demasiado grande"); return 0; }
    if (a.estbits > 0 && !(G.caps.bits & G3D4_C_ESTENCIL)) { a.estbits = 0; a.est = NULL; }
    if (!alvo_gpu(c, &a)) {
        char t[80];
        formatar_texto(t, sizeof t, "limpieza: %s", G.estado <= 0 ? "la GPU dejo de responder" : alvo_mot);
        motivo(t);
        return 0;
    }
    int tem_z = a.zbits > 0 || a.estbits > 0;
    unsigned mc = (m & GL_COLOR_BUFFER_BIT) ? 1u : 0u, mz = (m & GL_DEPTH_BUFFER_BIT) && a.z && c->masc_z ? 2u : 0u;
    unsigned me = (m & GL_STENCIL_BUFFER_BIT) && a.estbits > 0 && a.est ? 4u : 0u;
    if (!(mc | mz | me)) return 1;
    if (G_R500 && ((me && (G.r5_sem & R5S_EST)) || ((G.r5_sem & R5S_FBO) && c->fbo_ligado))) { motivo("limpieza: R500, estencil o FBO apagados por la autoprueba"); return 0; }   /* D490 */
    /* ¿entera? (sin tijera que recorte, todas las máscaras activas) */
    int entera = !c->tij_on || (c->tij[0] <= 0 && c->tij[1] <= 0 && c->tij[0] + c->tij[2] >= a.larg && c->tij[1] + c->tij[3] >= a.alt);
    int cmask = c->masc_cor[0] && c->masc_cor[1] && c->masc_cor[2] && (c->masc_cor[3] || !a.alfa);
    if (mc && !cmask) entera = 0;
    if (me && (c->est[0].masc_e & 0xFF) != 0xFF) entera = 0;
    int r;
    if (entera) {
        gpu3d_v4_limpar_t l;
        memset(&l, 0, sizeof l);
        l.alvo_cor = a.g->id; l.alvo_ze = tem_z ? a.gz->id : 0; l.mascara = mc | mz | me;
        for (int i = 0; i < 4; i++) l.cor[i] = fb(c->cor_limpa[i]);
        double z = (double)c->z_limpo;
        uint32_t w[2]; memcpy(w, &z, 8);
        l.z_lo = w[0]; l.z_hi = w[1]; l.est = (unsigned)c->est_limpo & 0xFFu;
        r = op_v4(GPU3D_OP_V4_LIMPAR, &l);
    } else {
        /* limpieza parcial: un rectángulo con el programa de color constante, con las máscaras y la tijera del estado */
        static float quad[4][4] = { { -1, -1, 0, 1 }, { 1, -1, 0, 1 }, { -1, 1, 0, 1 }, { 1, 1, 0, 1 } };
        float q[4][4];
        float zc = c->z_limpo * 2.0f - 1.0f;
        for (int i = 0; i < 4; i++) { q[i][0] = quad[i][0]; q[i][1] = quad[i][1]; q[i][2] = zc; q[i][3] = 1; }
        gpu3d_v4_des_t *d = aloca_zerado(sizeof *d);
        if (!d) return 0;
        d->programa = SLOT_LIMPAR; d->modo = G3D4_PRIM_TIRA; d->nverts = 4; d->n = 4; d->natrib = 1;
        d->at[0].ativo = 1; d->at[0].comps = 4; d->at[0].passo = 16; d->at[0].dados = P32(q);
        float cor[4]; memcpy(cor, c->cor_limpa, 16);
        d->unif[1] = P32(cor); d->nunif[1] = 1;
        static float kl[2][4][4];
        if (G_R500) {
            /* D490: el programa de las limpiezas traducido a la R500 (sesion_abrir) */
            float vp[8];
            r5_vista(c, vp);
            sgl_r5_constantes(&G.r5_limpar, 0, NULL, 0, vp, kl[0]);
            sgl_r5_constantes(&G.r5_limpar, 1, (const float (*)[4])cor, 1, vp, kl[1]);
            d->unif[0] = P32(kl[0]); d->nunif[0] = (unsigned)G.r5_limpar.nk[0];
            d->unif[1] = P32(kl[1]); d->nunif[1] = (unsigned)G.r5_limpar.nk[1];
        }
        d->alvo_cor = a.g->id; d->alvo_ze = tem_z ? a.gz->id : 0;
        gpu3d_v4_estado_t *e = &d->e;
        e->masc_cor = mc ? ((c->masc_cor[0] ? 1u : 0u) | (c->masc_cor[1] ? 2u : 0u) | (c->masc_cor[2] ? 4u : 0u) | (c->masc_cor[3] && a.alfa ? 8u : 0u)) : 0u;
        e->z_on = mz ? 1u : 0u; e->z_func = 7; e->z_escrita = mz ? 1u : 0u;
        if (me) {
            e->est_on = 1;
            for (int i = 0; i < 2; i++) {
                e->est[i].func = 7; e->est[i].ref = (unsigned)c->est_limpo & 0xFFu; e->est[i].masc_v = 0xFF; e->est[i].masc_e = c->est[0].masc_e & 0xFFu;
                e->est[i].falha = e->est[i].zfalha = e->est[i].zpassa = 2;
            }
        }
        e->tij_on = (unsigned)c->tij_on;
        for (int i = 0; i < 4; i++) { e->tij[i] = c->tij[i]; }
        e->vp[0] = 0; e->vp[1] = 0; e->vp[2] = a.larg; e->vp[3] = a.alt;
        e->z_escala = fb(0.5f); e->z_trasl = fb(0.5f);
        r = op_v4(GPU3D_OP_V4_DESENHAR, d);
        libera(d);
    }
    if (r != 0) { motivo(r < 0 ? "limpieza: la GPU dejo de responder" : "limpieza: el driver no la hizo"); return 0; }
    a.g->sujo = 1; c->gpu_pend = 1;
    G.n_lim++;
    return 1;
}

/* ------------------------------------------------------------ la autoprueba (contra la CPU) */
#define AP_L 64
#define AP_A 48
static const char *AP_VS =
    "attribute vec2 a_pos; attribute vec4 a_cor; attribute vec2 a_tc; uniform vec2 u_d; varying vec4 v_cor; varying vec2 v_tc;\n"
    "void main() { v_cor = a_cor; v_tc = a_tc; gl_Position = vec4(a_pos + u_d, 0.0, 1.0); }\n";
static const char *AP_FS =
    "precision mediump float; uniform sampler2D u_tex; varying vec4 v_cor; varying vec2 v_tc;\n"
    "void main() { vec4 t = texture2D(u_tex, v_tc); gl_FragColor = vec4(t.rgb * v_cor.rgb, v_cor.a); }\n";

/* dibuja la escena en el contexto actual (el de la autoprueba) y deja los píxeles en «px» */
static int ap_escena(unsigned char *px)
{
    GLuint vs = glCreateShader(GL_VERTEX_SHADER), fs = glCreateShader(GL_FRAGMENT_SHADER), pr = glCreateProgram();
    glShaderSource(vs, 1, &AP_VS, 0); glCompileShader(vs);
    glShaderSource(fs, 1, &AP_FS, 0); glCompileShader(fs);
    glAttachShader(pr, vs); glAttachShader(pr, fs);
    glBindAttribLocation(pr, 0, "a_pos"); glBindAttribLocation(pr, 1, "a_cor"); glBindAttribLocation(pr, 2, "a_tc");
    glLinkProgram(pr);
    GLint ok = 0;
    glGetProgramiv(pr, GL_LINK_STATUS, &ok);
    if (!ok) return 0;
    uint32_t tx[4] = { 0xFFFFFFFFu, 0xFF2060C0u, 0xFFC06020u, 0xFFFFFFFFu };     /* damero de 2x2 */
    unsigned char b[16];
    for (int i = 0; i < 4; i++) { b[i * 4] = (unsigned char)(tx[i] >> 16); b[i * 4 + 1] = (unsigned char)(tx[i] >> 8); b[i * 4 + 2] = (unsigned char)tx[i]; b[i * 4 + 3] = 255; }
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, b);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glUseProgram(pr);
    glUniform1i(glGetUniformLocation(pr, "u_tex"), 0);
    GLint ud = glGetUniformLocation(pr, "u_d");
    static const float pos[2][3][2] = { { { -0.8f, -0.7f }, { 0.7f, -0.6f }, { -0.1f, 0.8f } }, { { -0.5f, -0.5f }, { 0.9f, 0.1f }, { 0.2f, 0.9f } } };
    static const float cor[3][4] = { { 1, 0.5f, 0.5f, 1 }, { 0.5f, 1, 0.5f, 0.6f }, { 0.5f, 0.5f, 1, 0.6f } };
    static const float tc[3][2] = { { 0, 0 }, { 1, 0 }, { 0.5f, 1 } };
    glViewport(0, 0, AP_L, AP_A);
    glClearColor(0.1f, 0.2f, 0.3f, 1.0f);
    glClearDepthf(1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, cor);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, tc);
    for (int k = 0; k < 2; k++) {
        glUniform2f(ud, k ? 0.05f : 0.0f, 0.0f);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pos[k]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDisable(GL_BLEND);
    }
    glDisableVertexAttribArray(0); glDisableVertexAttribArray(1); glDisableVertexAttribArray(2);
    glReadPixels(0, 0, AP_L, AP_A, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glDeleteTextures(1, &t);
    glUseProgram(0);
    glDeleteProgram(pr); glDeleteShader(vs); glDeleteShader(fs);
    return 1;
}

/* ¿qué cara es la de frente para la GPU? Un triángulo antihorario con GL_CULL_FACE (se elimina la trasera): si no se
 * ve, esta GPU da la vuelta a las caras y se compensa en cada dibujo. 1 si se pudo decidir. */
static const char *OR_VS = "attribute vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }\n";
static const char *OR_FS = "precision mediump float; void main() { gl_FragColor = vec4(1.0); }\n";
static int orientacao(void)
{
    GLuint vs = glCreateShader(GL_VERTEX_SHADER), fs = glCreateShader(GL_FRAGMENT_SHADER), pr = glCreateProgram();
    glShaderSource(vs, 1, &OR_VS, 0); glCompileShader(vs);
    glShaderSource(fs, 1, &OR_FS, 0); glCompileShader(fs);
    glAttachShader(pr, vs); glAttachShader(pr, fs);
    glBindAttribLocation(pr, 0, "p");
    glLinkProgram(pr);
    static const float tri[3][2] = { { -0.8f, -0.8f }, { 0.8f, -0.8f }, { 0.0f, 0.8f } };    /* antihorario */
    static unsigned char px[AP_L * AP_A * 4];
    int visto[2] = { 0, 0 };
    glUseProgram(pr);
    glViewport(0, 0, AP_L, AP_A);
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, tri);
    for (int k = 0; k < 2; k++) {
        G.inv_frente = k;
        glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glReadPixels(0, 0, AP_L, AP_A, GL_RGBA, GL_UNSIGNED_BYTE, px);
        visto[k] = px[((AP_A / 3) * AP_L + AP_L / 2) * 4] > 128;
    }
    glDisableVertexAttribArray(0);
    glDisable(GL_CULL_FACE);
    glUseProgram(0);
    glDeleteProgram(pr); glDeleteShader(vs); glDeleteShader(fs);
    G.inv_frente = visto[0] ? 0 : visto[1] ? 1 : 0;
    return visto[0] != visto[1];
}

/* ------------------------------------------------------------ D490: la autoprueba de la R500, escena a escena
 * La misma idea que la de arriba, con lo que la traducción a la R500 y su driver hacen de nuevo: cada escena se dibuja por la
 * CPU y por la GPU en un contexto de 64x48 con Z y esténcil y se comparan los píxeles. Si una no cuadra, se prueban las otras
 * convenciones posibles de la tarjeta (signo de las derivadas, radianes en SIN/COS); si ninguna, eso va por la CPU en este
 * proceso (R5S_* o SGL_R5_OP_SEM_*) y la escena sale en el registro del kernel como MAL. La de vértices es la base de todo:
 * si no cuadra, la GPU no se usa. */
static GLuint ap_prog(const char *vs, const char *fs)
{
    GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER), p = glCreateProgram();
    glShaderSource(v, 1, &vs, 0); glCompileShader(v);
    glShaderSource(f, 1, &fs, 0); glCompileShader(f);
    glAttachShader(p, v); glAttachShader(p, f);
    glBindAttribLocation(p, 0, "p"); glBindAttribLocation(p, 1, "t");
    glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(p); return 0; }
    glUseProgram(p);
    return p;
}
static const char *AP_VS2 = "attribute vec2 p; attribute vec2 t; varying vec2 v; void main() { v = t; gl_Position = vec4(p, -0.4, 1.0); }\n";
/* un rectángulo de -0.9 a 0.9 con coordenadas de 0 a 1 */
static void ap_quad(void)
{
    static const float p[6][2] = { { -0.9f, -0.9f }, { 0.9f, -0.9f }, { 0.9f, 0.9f }, { -0.9f, -0.9f }, { 0.9f, 0.9f }, { -0.9f, 0.9f } };
    static const float t[6][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 0 }, { 1, 1 }, { 0, 1 } };
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, p);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, t);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(0); glDisableVertexAttribArray(1);
}
static void ap_inicio(void)
{
    glViewport(0, 0, AP_L, AP_A);
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE);
    glColorMask(1, 1, 1, 1);
    glClearColor(0.15f, 0.1f, 0.3f, 1.0f);
    glClearDepthf(1.0f); glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
}
static int ap_fim(GLuint p, unsigned char *px)
{
    glReadPixels(0, 0, AP_L, AP_A, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glUseProgram(0);
    glDeleteProgram(p);
    return 1;
}
static uint32_t ap_cor(int i) { static const uint32_t k[6] = { 0xFFE03020u, 0xFF20C040u, 0xFF3050E0u, 0xFFE0E040u, 0xFFC040C0u, 0xFF40D0D0u }; return k[i % 6]; }
static void ap_solida(GLenum alvo, int nivel, int l, int a, uint32_t c)
{
    static unsigned char b[32 * 32 * 4];
    for (int i = 0; i < l * a; i++) { b[i * 4] = (unsigned char)(c >> 16); b[i * 4 + 1] = (unsigned char)(c >> 8); b[i * 4 + 2] = (unsigned char)c; b[i * 4 + 3] = 255; }
    glTexImage2D(alvo, nivel, GL_RGBA, l, a, 0, GL_RGBA, GL_UNSIGNED_BYTE, b);
}

static int ap_mip_nivel = 1;      /* D642: el nivel que la escena hace elegir (2^n texels por píxel): 1 salvo en el diagnóstico de GCN */
static int ap_mip(unsigned char *px)
{
    GLuint p = ap_prog(AP_VS2, "precision mediump float; uniform sampler2D s; uniform vec2 k; varying vec2 v; void main() { gl_FragColor = texture2D(s, v * k); }\n");
    if (!p) return 0;
    glUniform2f(glGetUniformLocation(p, "k"), 1.8f * (float)(1 << ap_mip_nivel), 1.35f * (float)(1 << ap_mip_nivel));
    GLuint t;
    glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    for (int k = 0, l = 32; l >= 1; k++, l /= 2) ap_solida(GL_TEXTURE_2D, k, l, l, ap_cor(k));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    ap_inicio(); ap_quad();
    glDeleteTextures(1, &t);
    return ap_fim(p, px);
}
static int ap_cubo(unsigned char *px)
{
    GLuint p = ap_prog(AP_VS2, "precision mediump float; uniform samplerCube s; varying vec2 v;\n"
                               "void main() { gl_FragColor = textureCube(s, vec3(v.x * 2.0 - 1.0, v.y * 2.0 - 1.0, 0.6)); }\n");
    if (!p) return 0;
    GLuint t;
    glGenTextures(1, &t); glBindTexture(GL_TEXTURE_CUBE_MAP, t);
    for (int f = 0; f < 6; f++) ap_solida(GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)f, 0, 4, 4, ap_cor(f));
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    ap_inicio(); ap_quad();
    glDeleteTextures(1, &t);
    return ap_fim(p, px);
}
static int ap_estencil(unsigned char *px)
{
    GLuint p = ap_prog("attribute vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }\n",
                       "precision mediump float; uniform vec4 c; void main() { gl_FragColor = c; }\n");
    if (!p) return 0;
    GLint u = glGetUniformLocation(p, "c");
    static const float tri[3][2] = { { -0.7f, -0.8f }, { 0.8f, -0.3f }, { -0.2f, 0.8f } }, todo[4][2] = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
    ap_inicio();
    glEnable(GL_STENCIL_TEST);
    glEnableVertexAttribArray(0);
    glStencilFunc(GL_ALWAYS, 1, 0xFF); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glColorMask(0, 0, 0, 0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, tri);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glColorMask(1, 1, 1, 1);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, todo);
    glStencilFunc(GL_EQUAL, 1, 0xFF); glUniform4f(u, 0.9f, 0.2f, 0.1f, 1.0f); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glStencilFunc(GL_NOTEQUAL, 1, 0xFF); glUniform4f(u, 0.1f, 0.7f, 0.3f, 1.0f); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(0);
    glDisable(GL_STENCIL_TEST);
    return ap_fim(p, px);
}
static int ap_fluxo(unsigned char *px)
{
    GLuint p = ap_prog(AP_VS2, "precision mediump float; varying vec2 v;\n"
                               "void main() { float c = 0.0; for (int i = 0; i < 4; i++) { if (v.x > float(i) * 0.25) c += 0.2; }\n"
                               "  if (v.y > 0.85) discard;\n"
                               "  vec3 k = v.y < 0.4 ? vec3(c, 0.3, 0.1) : vec3(0.1, c, 0.7); gl_FragColor = vec4(k, 1.0); }\n");
    if (!p) return 0;
    ap_inicio(); ap_quad();
    return ap_fim(p, px);
}
static int ap_seno(unsigned char *px)
{
    GLuint p = ap_prog(AP_VS2, "precision mediump float; varying vec2 v;\n"
                               "void main() { gl_FragColor = vec4(0.5 + 0.5 * sin(v.x * 9.0 - 2.0), 0.5 + 0.5 * cos(v.y * 7.0 + 1.0), 0.5 + 0.5 * sin(v.x * 30.0), 1.0); }\n");
    if (!p) return 0;
    ap_inicio(); ap_quad();
    return ap_fim(p, px);
}
static int ap_deriv(unsigned char *px)
{
    GLuint p = ap_prog(AP_VS2, "#extension GL_OES_standard_derivatives : enable\nprecision mediump float; varying vec2 v;\n"
                               "void main() { gl_FragColor = vec4(0.5 + dFdx(v.x) * 16.0, 0.5 + dFdy(v.y) * 16.0, 0.5 - dFdx(v.y) * 16.0, 1.0); }\n");
    if (!p) return 0;
    ap_inicio(); ap_quad();
    return ap_fim(p, px);
}
static int ap_fcoord(unsigned char *px)
{
    GLuint p = ap_prog(AP_VS2, "precision mediump float; varying vec2 v;\n"
                               "void main() { gl_FragColor = vec4(fract(gl_FragCoord.x / 8.0), fract(gl_FragCoord.y / 8.0), gl_FragCoord.z, 1.0); }\n");
    if (!p) return 0;
    ap_inicio(); ap_quad();
    return ap_fim(p, px);
}
static int ap_fbo(unsigned char *px)
{
    GLuint p = ap_prog(AP_VS2, "precision mediump float; uniform sampler2D s; varying vec2 v; void main() { gl_FragColor = texture2D(s, v) * vec4(1.0, 0.8, 0.9, 1.0); }\n");
    if (!p) return 0;
    GLuint t, f, rb, tx;
    glGenTextures(1, &tx); glBindTexture(GL_TEXTURE_2D, tx);
    ap_solida(GL_TEXTURE_2D, 0, 4, 4, ap_cor(2));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &f); glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
    glGenRenderbuffers(1, &rb); glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, 64, 64);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb);
    glViewport(0, 0, 64, 64);
    glClearColor(0.8f, 0.6f, 0.2f, 1.0f); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glBindTexture(GL_TEXTURE_2D, tx);
    static const float tri[3][2] = { { -0.8f, -0.7f }, { 0.7f, -0.2f }, { 0.0f, 0.9f } }, tt[3][2] = { { 0, 0 }, { 1, 0 }, { 0.5f, 1 } };
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, tri); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, tt);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisableVertexAttribArray(0); glDisableVertexAttribArray(1);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, t);
    ap_inicio(); ap_quad();
    glDeleteFramebuffers(1, &f); glDeleteRenderbuffers(1, &rb); glDeleteTextures(1, &t); glDeleteTextures(1, &tx);
    return ap_fim(p, px);
}
static int ap_vertices(unsigned char *px)
{
    GLuint p = ap_prog("attribute vec3 p; attribute vec3 t; uniform mat4 m; uniform vec3 l; varying vec4 c;\n"
                       "void main() { vec4 q = m * vec4(p, 1.0); float d = max(dot(normalize((m * vec4(t, 0.0)).xyz), l), 0.0);\n"
                       "  c = vec4(vec3(0.2) + d * vec3(0.8, 0.6, 0.4), 1.0); gl_Position = q; }\n",
                       "precision mediump float; varying vec4 c; void main() { gl_FragColor = c; }\n");
    if (!p) return 0;
    /* una rejilla de 6x6 con relieve, girada y en perspectiva, con índices, Z y descarte de caras */
    static float vp[49][3], vn[49][3];
    static unsigned short ix[6 * 6 * 6];
    int ni = 0;
    for (int j = 0; j < 7; j++) for (int i = 0; i < 7; i++) {
        float x = (float)i / 3.0f - 1.0f, y = (float)j / 3.0f - 1.0f;
        vp[j * 7 + i][0] = x; vp[j * 7 + i][1] = y; vp[j * 7 + i][2] = ((i + j) & 1) ? 0.15f : -0.1f;
        vn[j * 7 + i][0] = x * 0.3f; vn[j * 7 + i][1] = y * 0.3f; vn[j * 7 + i][2] = 1.0f;
    }
    for (int j = 0; j < 6; j++) for (int i = 0; i < 6; i++) {
        unsigned short a = (unsigned short)(j * 7 + i);
        ix[ni++] = a; ix[ni++] = (unsigned short)(a + 1); ix[ni++] = (unsigned short)(a + 8);
        ix[ni++] = a; ix[ni++] = (unsigned short)(a + 8); ix[ni++] = (unsigned short)(a + 7);
    }
    /* rotación en x de 0,5 rad y en z de 0,3, perspectiva sencilla (w = 1.6 - z * 0.5) */
    static const float m[16] = { 0.7646f, 0.2365f, 0.0f, 0.1129f, -0.2365f, 0.6852f, 0.4794f, 0.2397f, 0.1129f, -0.3273f, 0.8776f, -0.4388f, 0.0f, 0.0f, 0.0f, 1.6f };
    glUniformMatrix4fv(glGetUniformLocation(p, "m"), 1, GL_FALSE, m);
    glUniform3f(glGetUniformLocation(p, "l"), 0.3f, 0.4f, 0.866f);
    ap_inicio();
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS);
    glEnable(GL_CULL_FACE); glCullFace(GL_BACK);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, vp); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, vn);
    glDrawElements(GL_TRIANGLES, ni, GL_UNSIGNED_SHORT, ix);
    glDisableVertexAttribArray(0); glDisableVertexAttribArray(1);
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
    return ap_fim(p, px);
}

typedef struct { const char *nome; int (*f)(unsigned char *); uint32_t sem, op_sem; uint32_t alt[3]; const char *se_mal; } ap_cena_t;
static const ap_cena_t AP_R5[] = {
    { "vertices", ap_vertices, 0, 0, { 0, 0, 0 }, "la GPU no se usa" },
    { "mipmaps", ap_mip, R5S_MIP, 0, { 0, 0, 0 }, "texturas con mipmaps por la CPU" },
    { "cubo", ap_cubo, R5S_CUBO, 0, { 0, 0, 0 }, "texturas cubo por la CPU" },
    { "estencil", ap_estencil, R5S_EST, 0, { 0, 0, 0 }, "esténcil por la CPU" },
    { "fbo", ap_fbo, R5S_FBO, 0, { 0, 0, 0 }, "dibujos en FBO por la CPU" },
    { "control de flujo", ap_fluxo, 0, SGL_R5_OP_SEM_PRED | SGL_R5_OP_SEM_KILL, { 0, 0, 0 }, "condiciones por pixel y discard por la CPU" },
    { "seno", ap_seno, 0, SGL_R5_OP_SEM_TRIG, { SGL_R5_OP_SENO_RAD, 0, 0 }, "seno y coseno por la CPU" },
    { "derivadas", ap_deriv, 0, SGL_R5_OP_SEM_DERIV, { SGL_R5_OP_DDY_NEG, SGL_R5_OP_DDX_NEG, SGL_R5_OP_DDX_NEG | SGL_R5_OP_DDY_NEG }, "dFdx/dFdy por la CPU" },
    { "gl_FragCoord", ap_fcoord, 0, SGL_R5_OP_SEM_FCOORD, { 0, 0, 0 }, "gl_FragCoord por la CPU" },
};

static void r5_anotar(const char *t)
{
    if (G.r5_nres < 16) copia_texto(G.r5_res[G.r5_nres++], t, sizeof G.r5_res[0]);
    op(GPU3D_OP_V4_INFORME, 3, (unsigned)tam_texto(t), 0, t);
}

/* CPU contra GPU de una escena: píxeles distintos (más de 10 en un canal), -1 si no se pudo dibujar; *usada: la GPU dibujó */
static int ap_dif(int (*f)(unsigned char *), int *usada)
{
    static unsigned char a[AP_L * AP_A * 4], b[AP_L * AP_A * 4];
    int modo = G.modo;
    G.modo = 0;
    int ok = f(a);
    G.modo = modo;
    unsigned d0 = G.n_des;
    int ok2 = ok && G.estado > 0 && f(b);
    *usada = G.n_des > d0;
    if (!ok || !ok2) return -1;
    int dif = 0;
    for (int i = 0; i < AP_L * AP_A; i++) {
        int mal = 0;
        for (int k = 0; k < 3; k++) { int x = a[i * 4 + k] - b[i * 4 + k]; if (x < 0) x = -x; if (x > 10) mal = 1; }
        dif += mal;
    }
    return dif;
}

/* 0 si la escena de vértices no cuadra (no hay que usar la GPU) */
static int r5_provas(void)
{
    static uint32_t destino[AP_L * AP_A];
    struct sgl_ctx *es1_antes = sgl_contexto_atual();   /* D642: crear el de la autoprueba lo cambia; al destruirlo se repone */
    struct sgl_ctx *base = sgl_criar_contexto_mem(destino, AP_L, AP_A, 24);
    if (!base) return 1;
    sgl2_ctx_t *anterior = sgl2_C, *c = sgl2_criar(base, 24, 8);
    if (!c) { sgl_destruir_contexto(base); sgl_usar_contexto(es1_antes); return 1; }
    sgl2_usar(c);
    int bien_todo = 1;
    char t[150];
    for (unsigned i = 0; i < sizeof AP_R5 / sizeof AP_R5[0] && G.estado > 0; i++) {
        const ap_cena_t *e = &AP_R5[i];
        int usada = 0, d = ap_dif(e->f, &usada), lim = AP_L * AP_A / 25;
        int bien = d >= 0 && usada && d <= lim;
        uint32_t achada = 0;
        for (int k = 0; k < 3 && !bien && e->alt[k] && G.estado > 0; k++) {
            G.r5_opcoes |= e->alt[k];
            int u2 = 0, d2 = ap_dif(e->f, &u2);
            if (d2 >= 0 && u2 && d2 <= lim) { bien = 1; achada = e->alt[k]; d = d2; usada = u2; break; }
            G.r5_opcoes &= ~e->alt[k];
        }
        if (G.estado <= 0) { formatar_texto(t, sizeof t, "autoprueba R500, %s: la GPU dejo de responder", e->nome); r5_anotar(t); bien_todo = 0; break; }
        if (bien) formatar_texto(t, sizeof t, "autoprueba R500, %s: BIEN (%d pixeles distintos de %d)%s", e->nome, d, AP_L * AP_A,
                                 achada ? " con la otra convencion de la tarjeta" : "");
        else {
            formatar_texto(t, sizeof t, "autoprueba R500, %s: MAL (%d pixeles distintos%s): %s", e->nome, d,
                           !usada ? ", la GPU no dibujo" : "", e->se_mal);
            G.r5_sem |= e->sem; G.r5_opcoes |= e->op_sem;
            if (i == 0) bien_todo = 0;
        }
        r5_anotar(t);
        if (!bien_todo) break;
    }
    formatar_texto(t, sizeof t, "autoprueba R500: opciones %x, apagado %x", G.r5_opcoes, G.r5_sem);
    r5_anotar(t);
    sgl2_usar(anterior);
    sgl2_destruir(c);
    sgl_destruir_contexto(base);
    sgl_usar_contexto(es1_antes);
    return bien_todo;
}

/* ------------------------------------------------------------ D642: la autoprueba de GCN (Carrizo), escena a escena
 * Como la de la R500: cada escena por la CPU y por la GPU, y se comparan. Las tres primeras son la base (vértices con
 * índices, Z y descarte de caras; IF, bucle y discard, que es todo el manejo de EXEC; y dibujar en un FBO y muestrearlo):
 * si una no cuadra, la GPU no se usa. Las demás apagan solo su pieza (G4V4_SEM_*: el traductor deja de usarla y esos
 * programas van por la CPU; los niveles de las texturas, G.gcn_mip_nao). */
static int ap_duas(unsigned char *px)
{
    GLuint p = ap_prog(AP_VS2, "precision mediump float; uniform sampler2D s; uniform sampler2D r; varying vec2 v;\n"
                               "void main() { gl_FragColor = vec4(texture2D(s, v).rg, texture2D(r, v.yx).b, 1.0); }\n");
    if (!p) return 0;
    GLuint t[2];
    glGenTextures(2, t);
    for (int k = 0; k < 2; k++) {
        static unsigned char b[8 * 8 * 4];
        for (int i = 0; i < 64; i++) { b[i * 4] = (unsigned char)(k ? 40 : 30 * (i % 8)); b[i * 4 + 1] = (unsigned char)(k ? 90 : 30 * (i / 8)); b[i * 4 + 2] = (unsigned char)(k ? 28 * (i % 8) + 20 : 10); b[i * 4 + 3] = 255; }
        glActiveTexture(GL_TEXTURE0 + (GLenum)k);
        glBindTexture(GL_TEXTURE_2D, t[k]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, b);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(glGetUniformLocation(p, "s"), 0); glUniform1i(glGetUniformLocation(p, "r"), 1);
    ap_inicio(); ap_quad();
    glDeleteTextures(2, t);
    return ap_fim(p, px);
}
static int ap_indice(unsigned char *px)
{
    GLuint p = ap_prog(AP_VS2, "precision mediump float; uniform vec3 k[4]; varying vec2 v;\n"
                               "void main() { int i = int(v.x * 3.99); gl_FragColor = vec4(k[i] * (0.5 + 0.5 * v.y), 1.0); }\n");
    if (!p) return 0;
    static const float k[12] = { 0.9f, 0.1f, 0.2f, 0.2f, 0.8f, 0.3f, 0.1f, 0.3f, 0.9f, 0.8f, 0.8f, 0.1f };
    glUniform3fv(glGetUniformLocation(p, "k"), 4, k);
    ap_inicio(); ap_quad();
    return ap_fim(p, px);
}
static int ap_face(unsigned char *px)
{
    GLuint p = ap_prog(AP_VS2, "precision mediump float; varying vec2 v;\n"
                               "void main() { gl_FragColor = gl_FrontFacing ? vec4(0.2, 0.8, v.x, 1.0) : vec4(0.9, 0.2, v.y, 1.0); }\n");
    if (!p) return 0;
    /* dos triángulos: uno antihorario (de frente) y otro horario (de espaldas) */
    static const float q[6][2] = { { -0.9f, -0.9f }, { 0.0f, -0.9f }, { -0.45f, 0.9f }, { 0.1f, -0.9f }, { 0.5f, 0.9f }, { 0.9f, -0.9f } };
    static const float t[6][2] = { { 0, 0 }, { 1, 0 }, { 0.5f, 1 }, { 0, 0 }, { 0.5f, 1 }, { 1, 0 } };
    ap_inicio();
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, q); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, t);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(0); glDisableVertexAttribArray(1);
    return ap_fim(p, px);
}

/* La escena de los mipmaps no cuadró: qué color (de qué nivel) leyó la GPU en cada nivel, para dar con la disposición
 * que espera el hardware (cada nivel de la textura es de un color: ap_cor). Una línea por nivel en el registro. */
static void gcn_mip_diag(void)
{
    static unsigned char g[AP_L * AP_A * 4];
    char t[150];
    for (int n = 0; n <= 5 && G.estado > 0; n++) {
        int de[6] = { 0, 0, 0, 0, 0, 0 }, outros = 0, fundo = 0;
        uint32_t primeiro = 0;
        unsigned d0 = G.n_des;
        ap_mip_nivel = n;
        int ok = ap_mip(g);
        ap_mip_nivel = 1;
        if (!ok || G.n_des == d0) continue;
        for (int i = 0; i < AP_L * AP_A; i++) {
            int r = g[i * 4], v = g[i * 4 + 1], b = g[i * 4 + 2], k;
            if (r > 28 && r < 48 && v > 15 && v < 36 && b > 66 && b < 87) { fundo++; continue; }   /* el borrado (0.15, 0.1, 0.3) */
            for (k = 0; k < 6; k++) {
                uint32_t c = ap_cor(k);
                int dr = r - (int)((c >> 16) & 255), dv = v - (int)((c >> 8) & 255), db = b - (int)(c & 255);
                if (dr > -11 && dr < 11 && dv > -11 && dv < 11 && db > -11 && db < 11) break;
            }
            if (k < 6) de[k]++;
            else if (!outros++) primeiro = (uint32_t)r << 16 | (uint32_t)v << 8 | (uint32_t)b;
        }
        formatar_texto(t, sizeof t, "autoprueba GCN, mipmaps: pidiendo el nivel %d la GPU da %d %d %d %d %d %d pixeles con el color de los niveles 0-5 y %d de otro (el primero %x)",
                       n, de[0], de[1], de[2], de[3], de[4], de[5], outros, primeiro);
        r5_anotar(t);
    }
}

typedef struct { const char *nome; int (*f)(unsigned char *); uint32_t sem; int mip, base; const char *se_mal; } ap_gcn_t;
static const ap_gcn_t AP_GCN[] = {
    { "vertices", ap_vertices, 0, 0, 1, "la GPU no se usa" },
    { "control de flujo", ap_fluxo, G4V4_SEM_FLUXO, 0, 1, "la GPU no se usa" },
    { "fbo", ap_fbo, 0, 0, 1, "la GPU no se usa" },
    { "mipmaps", ap_mip, 0, 1, 0, "texturas con mipmaps por la CPU" },
    { "seno", ap_seno, G4V4_SEM_TRIG, 0, 0, "seno, coseno, exp2, log2 y pow por la CPU" },
    { "derivadas", ap_deriv, G4V4_SEM_DERIV, 0, 0, "dFdx/dFdy por la CPU" },
    { "gl_FragCoord", ap_fcoord, G4V4_SEM_POS, 0, 0, "gl_FragCoord por la CPU" },
    { "gl_FrontFacing", ap_face, G4V4_SEM_FACE, 0, 0, "gl_FrontFacing por la CPU" },
    { "dos texturas", ap_duas, G4V4_SEM_TAB, 0, 0, "los programas con mas de una textura por la CPU" },
    { "indice dinamico", ap_indice, G4V4_SEM_IND, 0, 0, "uniformes con indice dinamico por la CPU" },
};

/* 0 si una de las escenas de base no cuadra (no hay que usar la GPU) */
static int gcn_provas(void)
{
    static uint32_t destino[AP_L * AP_A];
    struct sgl_ctx *es1_antes = sgl_contexto_atual();   /* D642: crear el de la autoprueba lo cambia; al destruirlo se repone */
    struct sgl_ctx *base = sgl_criar_contexto_mem(destino, AP_L, AP_A, 24);
    if (!base) return 1;
    sgl2_ctx_t *anterior = sgl2_C, *c = sgl2_criar(base, 24, 8);
    if (!c) { sgl_destruir_contexto(base); sgl_usar_contexto(es1_antes); return 1; }
    sgl2_usar(c);
    int bien_todo = 1;
    char t[150];
    for (unsigned i = 0; i < sizeof AP_GCN / sizeof AP_GCN[0] && G.estado > 0; i++) {
        const ap_gcn_t *e = &AP_GCN[i];
        if (e->sem && (G.caps.formato_info & e->sem)) {          /* ya apagada por gpu3d-gcn.conf */
            formatar_texto(t, sizeof t, "autoprueba GCN, %s: sin probar (pieza apagada por la configuracion)", e->nome);
            r5_anotar(t);
            continue;
        }
        int usada = 0, d = ap_dif(e->f, &usada), lim = AP_L * AP_A / 25;
        int bien = d >= 0 && usada && d <= lim;
        if (G.estado <= 0) { formatar_texto(t, sizeof t, "autoprueba GCN, %s: la GPU dejo de responder", e->nome); r5_anotar(t); bien_todo = 0; break; }
        if (bien) formatar_texto(t, sizeof t, "autoprueba GCN, %s: BIEN (%d pixeles distintos de %d)", e->nome, d, AP_L * AP_A);
        else {
            formatar_texto(t, sizeof t, "autoprueba GCN, %s: MAL (%d pixeles distintos%s): %s", e->nome, d, !usada ? ", la GPU no dibujo" : "", e->se_mal);
            if (e->base) bien_todo = 0;
            else if (e->mip) G.gcn_mip_nao = 1;
            else G.gcn_sem |= e->sem;
        }
        r5_anotar(t);
        /* el detalle por niveles: si la escena falló, o si se pide con SAGUI_GL_V4_MIPDIAG=1 (la escena solo mira el nivel 1) */
        if (e->mip && usada && (!bien || env_um("SAGUI_GL_V4_MIPDIAG"))) { int era = G.gcn_mip_nao; G.gcn_mip_nao = 0; gcn_mip_diag(); G.gcn_mip_nao = era; }
        if (!bien_todo) break;
    }
    formatar_texto(t, sizeof t, "autoprueba GCN: piezas apagadas %x (por la configuracion %x), mipmaps %s", G.gcn_sem, G.caps.formato_info, G.gcn_mip_nao ? "por la CPU" : "por la GPU");
    r5_anotar(t);
    sgl2_usar(anterior);
    sgl2_destruir(c);
    sgl_destruir_contexto(base);
    sgl_usar_contexto(es1_antes);
    return bien_todo;
}

/* D490: un informe de texto para es20demo --informe y es20conf (y una línea en el registro del kernel) */
void sgl2_gpu_anotar(const char *t) { if (G.estado > 0) op(GPU3D_OP_V4_INFORME, 3, (unsigned)tam_texto(t), 0, t); }
int sgl2_gpu_informe(char *s, int max)
{
    int n = 0;
    if (max < 1) return 0;
    s[0] = 0;
    n += formatar_texto(s + n, (size_t)(max - n), "gpu3d v4: estado %d, formato %s, caras %s; %u dibujos y %u limpiezas por la GPU, %u devueltos a la CPU\n",
                        G.estado, G.estado > 0 ? (G_R500 ? "R500 (D490)" : G.caps.formato == G3D4_FMT_R600 ? "R600 (D491)" : G.caps.formato == G3D4_FMT_INTEL ? "Intel (D518)" : G.caps.formato == G3D4_FMT_GCN ? "GCN (D642)" : "TGSI (D480)") : "-", G.inv_frente ? "invertidas" : "como ES 2.0", G.n_des, G.n_lim, G.n_cpu);
    if (G_R500 && n < max) n += formatar_texto(s + n, (size_t)(max - n), "R500: %u traducciones (%u con variantes por uniformes), opciones %x, apagado %x\n",
                                            G.r5_trad, G.r5_var, G.r5_opcoes, G.r5_sem);
    for (int i = 0; i < G.r5_nres && n < max; i++) n += formatar_texto(s + n, (size_t)(max - n), "  %s\n", G.r5_res[i]);
    for (int i = 0; i < G.r5_nmot && n < max; i++) n += formatar_texto(s + n, (size_t)(max - n), "  programas por la CPU (%u): %s\n", G.r5_motn[i], G.r5_mot[i]);
    if (n < max - 1) n += sgl2_gpu_motivos(s + n, max - n);
    return n < max ? n : max - 1;
}

static int autoprova(void)
{
    static uint32_t destino[AP_L * AP_A];
    struct sgl_ctx *es1_antes = sgl_contexto_atual();   /* D642: crear el de la autoprueba lo cambia; al destruirlo se repone */
    struct sgl_ctx *base = sgl_criar_contexto_mem(destino, AP_L, AP_A, 16);
    if (!base) return 1;      /* sin memoria: no se puede probar, se confía */
    sgl2_ctx_t *anterior = sgl2_C, *c = sgl2_criar(base, 16, 0);
    if (!c) { sgl_destruir_contexto(base); sgl_usar_contexto(es1_antes); return 1; }
    static unsigned char cpu[AP_L * AP_A * 4], gpu[AP_L * AP_A * 4];
    int modo = G.modo;
    sgl2_usar(c);
    G.modo = 0;
    int a = ap_escena(cpu);
    G.modo = 1;
    unsigned d0 = G.n_des;
    int b = a && ap_escena(gpu);
    int usada = G.n_des > d0;
    int orient = b && orientacao();
    sgl2_usar(anterior);
    G.modo = modo;
    sgl2_destruir(c);
    sgl_destruir_contexto(base);
    sgl_usar_contexto(es1_antes);
    unsigned dif = 0;
    if (b) {
        for (int i = 0; i < AP_L * AP_A; i++) {
            int mal = 0;
            for (int k = 0; k < 3; k++) { int x = cpu[i * 4 + k] - gpu[i * 4 + k]; if (x < 0) x = -x; if (x > 10) mal = 1; }
            dif += (unsigned)mal;
        }
    }
    int bien = a && b && usada && orient && dif <= (unsigned)(AP_L * AP_A) / 25;    /* hasta un 4 % de píxeles distintos (bordes) */
    op(GPU3D_OP_V4_INFORME, bien ? 1 : 2, dif, (unsigned)G.inv_frente, 0);
    if (bien && G_R500) bien = r5_provas();   /* D490: las escenas de lo nuevo de la R500 */
    if (bien && G.caps.formato == G3D4_FMT_GCN) bien = gcn_provas();   /* D642: las de GCN */
    return bien;
}
