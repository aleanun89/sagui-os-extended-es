// SPDX-License-Identifier: GPL-2.0-or-later
/* gpu3d_r600_v4.inc - gpu3d v4 (D491) en las Radeon R6xx/R7xx: los sombreadores de SaguiGL 2.0 por la GPU.
 *
 * Se incluye al final de gpu3d_r600.c (usa su cola, sus vallas, sus arenas de VRAM y su ventana móvil). La libsgl
 * traduce la RI de cada programa al código de la R600/R700 (userland/libsgl/sgl_r600.c, formato kernel/inc/r600_v4.h);
 * aquí se comprueba (r6v4_validar: nada que no sea flujo, ALU, lecturas o exportaciones a la pantalla), se copia a la
 * VRAM y se dibuja con el estado de ES 2.0 que manda la libsgl.
 *
 * Memoria (toda dentro de la zona del 3D, en la VRAM): un montón de programas de 1 MB (el de fragmentos de cada
 * programa y hasta 4 variantes del de vértices, una por formato de los atributos), un anillo de 4 MB para los vértices
 * y los índices de cada dibujo (al dar la vuelta se espera a la GPU) y un montón de recursos (texturas 2D con sus
 * niveles, cubos, destinos de color y Z/esténcil) con hasta 96 MB. Se reparten la primera vez que se usan y se sueltan
 * al cerrar el motor (soltar_tudo).
 *
 * Cada dibujo pone todo su estado (destino, programas, SPI, texturas, atributos, Z/esténcil/mezcla/tijera/vista) salvo
 * las constantes, que se mandan solo si cambian; así nada depende de lo que dejaron v1-v3 o la presentación (D432). Al
 * volver a v1-v3 (modo_sh 4) se deshace lo que ellos no ponen (r6v4_sair).
 *
 * Se anuncia solo en las tarjetas de v4_confirmadas (probadas en hardware: la HD 4500 del dv7, 1002:9553); en las demás
 * R6xx/R7xx, con «inicio 28ffc 40» en /sistema/conf/gpu3d-r600.conf («inicio 28ffc 80» lo quita en cualquiera). Aun así la libsgl hace su autoprueba v4
 * contra la CPU y, si no cuadra, todo sigue por la CPU; una GPU que no responde apaga el 3D como siempre (vigilante). */

#define R3D_COM_V4   0x40u   /* v4 en una tarjeta sin confirmar */
#define R3D_SEM_V4   0x80u   /* sin v4 */
#define R3D_V4_SYNC  0x100u  /* cada dibujo v4 se espera y se dice (r600 v4 sinc) */

#define V4_PROG_HEAP (1u << 20)
#define V4_VB_BYTES  (4u << 20)
#define V4_RES_MAX   (96u << 20)
#define V4_RES_MIN   (4u << 20)
#define V4_VARIANTES 4
#define V4_SLOT_VAR(id, k) (G3D4_PROGRAMAS + (int)(id) * V4_VARIANTES + (k))
#define V4_SLOT_LIMPAR     (G3D4_PROGRAMAS * (V4_VARIANTES + 1))
#define V4_LADO      2048
#define V4_ALIN      4096u
#define V4_PAD       32u     /* bytes de relleno tras cada trozo de vértices (la lectura MEGA_FETCH es de 32) */

typedef struct {
    uint8_t  usado, tipo, zbits, est;
    uint16_t larg, alt, niveis;
    uint32_t mc, bytes;
    uint8_t  tc_sujo;                  /* lo escribió la CPU o la GPU desde la última invalidación de la caché de texturas */
} v4_rec_t;
typedef struct { uint8_t usado; uint32_t chave, mc, uso; } v4_var_t;
typedef struct {
    bool       usado;
    r6v4_cab_t vs, fs;
    uint32_t  *vs_cod;
    uint32_t   mc_fs;
    v4_var_t   var[V4_VARIANTES];
} v4_prog_t;

static v4_rec_t   v4r[G3D4_RECURSOS];
static v4_prog_t  v4p[G3D4_PROGRAMAS];
static g3d_buffer_t v4_bprog, v4_bvb, v4_bres, v4_gcor, v4_gz;
static g3d_vbmonte_t v4_mprog, v4_mres;
static bool     v4_pronto, v4_c_ok, v4_anunciado, v4_sh_sujo;   /* sh_sujo: código escrito sin invalidar la caché */
static uint32_t v4_vb_pos, v4_relogio;
static uint32_t v4_cvs[G3D4_UNIF_MAX * 4], v4_cfs[G3D4_UNIF_MAX * 4], v4_ncvs, v4_ncfs;
static int      v4_alvo_cor, v4_alvo_ze;
static r6v4_cab_t v4_lim_vs, v4_lim_fs;
static uint32_t v4_lim_mc_vs, v4_lim_mc_fs;
static uint32_t v4_n_des, v4_n_lim, v4_n_sub, v4_n_ler, v4_n_prog, v4_n_rech, v4_n_var, v4_n_voltas, v4_kb, v4_n_gart;
static uint32_t v4_lote[4096 + 2 * G3D4_UNIF_MAX * 4];
static uint32_t v4_tmp[8192];

static const struct { uint16_t fab, modelo; } v4_confirmadas[] = {
    { 0x1002, 0x9553 },   /* HD 4500 (RV710) del HP dv7: confirmada el 2026-11-26 (autoprueba v4 BIEN, es20conf 156/0 con 80 dibujos por la
                           * GPU, glmark2 482; D491). El mantenedor: «si funciona ya no es experimental» */
};
static bool v4_confirmada(void)
{
    for (unsigned k = 0; k < sizeof v4_confirmadas / sizeof v4_confirmadas[0]; k++)
        if (v4_confirmadas[k].fab && v4_confirmadas[k].fab == disp3.fabricante && v4_confirmadas[k].modelo == disp3.modelo) return true;
    return false;
}

static void v4_reiniciar(void)
{
    for (int i = 0; i < G3D4_PROGRAMAS; i++) if (v4p[i].vs_cod) kfree(v4p[i].vs_cod);
    memset(v4p, 0, sizeof v4p); memset(v4r, 0, sizeof v4r);
    memset(&v4_bprog, 0, sizeof v4_bprog); memset(&v4_bvb, 0, sizeof v4_bvb); memset(&v4_bres, 0, sizeof v4_bres);
    v4_pronto = v4_c_ok = false; v4_vb_pos = 0; v4_alvo_cor = v4_alvo_ze = 0;
}

static uint32_t v4_grupo(void) { return alin_passo > 64 ? (uint32_t)alin_passo * 4u : 256u; }

/* El montón de programas, el anillo de vértices y el de recursos; y los programas de limpiar del driver. */
static int v4_preparar(void)
{
    if (v4_pronto) return G3D_OK;
    if (!g3d_buffer_criar(&arena, &v4_bprog, G3D_BUF_LOTE, V4_PROG_HEAP, 4096)) return G3D_NAO;
    if (!g3d_buffer_criar(&arena, &v4_bvb, G3D_BUF_VERTICES, V4_VB_BYTES, 4096) && !criar_grande(&v4_bvb, G3D_BUF_VERTICES, V4_VB_BYTES)) {
        soltar(&v4_bprog); return G3D_NAO;
    }
    uint64_t livre = g3d_arena_livre(arena_g_ok ? &arena_g : &arena) * 3 / 4;
    uint32_t t = livre > V4_RES_MAX ? V4_RES_MAX : (uint32_t)livre & ~(V4_RES_MIN - 1u);
    for (; t >= V4_RES_MIN; t = (t / 2) & ~(V4_RES_MIN - 1u))
        if (criar_grande(&v4_bres, G3D_BUF_TEXTURA, t)) break;
    if (t < V4_RES_MIN) { soltar(&v4_bprog); soltar(&v4_bvb); return G3D_NAO; }
    g3d_vbmonte_iniciar(&v4_mprog, V4_PROG_HEAP);
    g3d_vbmonte_iniciar(&v4_mres, t);
    /* los de limpiar, al final del montón de programas */
    static uint32_t c[16];
    int n = r6v4_limpar_vs(c, &v4_lim_vs, r7);
    if (!g3d_vbmonte_criar(&v4_mprog, V4_SLOT_LIMPAR, 1024)) { soltar(&v4_bprog); soltar(&v4_bvb); soltar(&v4_bres); return G3D_NAO; }
    v4_lim_mc_vs = ((uint32_t)v4_bprog.gpu + v4_mprog.off[V4_SLOT_LIMPAR] + 255u) & ~255u;
    v4_lim_mc_fs = v4_lim_mc_vs + 256u;
    if (!r3_escrever(v4_lim_mc_vs, (const uint8_t *)c, (uint32_t)n * 4u)) return G3D_NAO;
    n = r6v4_limpar_fs(c, &v4_lim_fs, r7);
    if (!r3_escrever(v4_lim_mc_fs, (const uint8_t *)c, (uint32_t)n * 4u)) return G3D_NAO;
    v4_pronto = true; v4_sh_sujo = true;
    klog("[GPU3D] r600 v4 (D491): programas 1 MB en MC %x, anillo de vertices 4 MB en MC %x, recursos %u MB en MC %x\n",
         (uint32_t)v4_bprog.gpu, (uint32_t)v4_bvb.gpu, t >> 20, (uint32_t)v4_bres.gpu);
    return G3D_OK;
}

static int v4_caps(gpu3d_v4_caps_t *c)
{
    VIGIA_MARCO();   /* D493 */
    if (!cp_ligado) return G3D_FALHA;
    bool sim = ((r3_dep & R3D_COM_V4) || v4_confirmada()) && !(r3_dep & R3D_SEM_V4);
    if (!v4_anunciado) {
        v4_anunciado = true;
        klog("[GPU3D] r600 v4 (D491): %s\n", sim ? "anunciado (la libsgl hara su autoprueba contra la CPU)" :
             (r3_dep & R3D_SEM_V4) ? "sin anunciar: lo quita gpu3d-r600.conf" :
             "sin anunciar: tarjeta sin confirmar (\"inicio 28ffc 40\" en /sistema/conf/gpu3d-r600.conf lo pide)");
    }
    if (!sim) return G3D_NAO;
    c->bits = G3D4_C_ESTENCIL | G3D4_C_CUBO;
    c->max_lado = V4_LADO;
    c->max_bytes = G3D4_BYTES_MAX;
    c->formato = G3D4_FMT_R600;
    c->formato_info = (uint32_t)familia | (r7 ? R6V4_CAPS_R7 : 0u);
    return G3D_OK;
}

/* La dirección (alineada) de un hueco del montón de programas. */
static uint32_t v4_mc_prog(int vaga) { return ((uint32_t)v4_bprog.gpu + v4_mprog.off[vaga] + 255u) & ~255u; }

static void v4_prog_soltar(unsigned id)
{
    v4_prog_t *p = &v4p[id];
    if (!p->usado) return;
    g3d_vbmonte_soltar(&v4_mprog, (int)id);
    for (int k = 0; k < V4_VARIANTES; k++) if (p->var[k].usado) g3d_vbmonte_soltar(&v4_mprog, V4_SLOT_VAR(id, k));
    if (p->vs_cod) kfree(p->vs_cod);
    memset(p, 0, sizeof *p);
}

static int v4_programa(unsigned id, const char *vs, unsigned nvs, const char *fs, unsigned nfs)
{
    VIGIA_MARCO();   /* D493 */
    if (!cp_ligado) return G3D_FALHA;
    if (id >= G3D4_PROGRAMAS) return G3D_NAO;
    if (v4p[id].usado) {
        if (r3_ocioso() != G3D_OK) return G3D_FALHA;   /* un dibujo en cola puede usar su código */
        v4_prog_soltar(id);
    }
    if (!vs) return G3D_OK;
    int r = v4_preparar();
    if (r != G3D_OK) return r;
    /* copia a la memoria del kernel antes de comprobar (otro hilo del programa podría cambiarla después) */
    uint8_t *cv = kmalloc(nvs), *cf = kmalloc(nfs);
    if (!cv || !cf) { if (cv) kfree(cv); if (cf) kfree(cf); return G3D_NAO; }
    memcpy(cv, vs, nvs); memcpy(cf, fs, nfs);
    char m[80];
    bool ok = r6v4_validar(cv, nvs, 0, r7, m, sizeof m);
    if (ok) ok = r6v4_validar(cf, nfs, 1, r7, m, sizeof m);
    if (!ok) {
        if (v4_n_rech++ < 8) klog("[GPU3D] r600 v4: programa %u rechazado al comprobarlo: %s\n", id, m);
        kfree(cv); kfree(cf);
        return G3D_NAO;
    }
    v4_prog_t *p = &v4p[id];
    memcpy(&p->vs, cv, sizeof p->vs);
    memcpy(&p->fs, cf, sizeof p->fs);
    uint32_t bv = p->vs.npal * 4u, bfs = p->fs.npal * 4u;
    p->vs_cod = kmalloc(bv);
    if (!p->vs_cod || !g3d_vbmonte_criar(&v4_mprog, (int)id, bfs + 256u)) {
        if (p->vs_cod) kfree(p->vs_cod);
        memset(p, 0, sizeof *p); kfree(cv); kfree(cf);
        return G3D_NAO;
    }
    memcpy(p->vs_cod, cv + sizeof p->vs, bv);
    p->mc_fs = v4_mc_prog((int)id);
    ok = r3_escrever(p->mc_fs, cf + sizeof p->fs, bfs);
    kfree(cv); kfree(cf);
    if (!ok) { g3d_vbmonte_soltar(&v4_mprog, (int)id); kfree(p->vs_cod); memset(p, 0, sizeof *p); return G3D_NAO; }
    p->usado = true;
    v4_sh_sujo = true;
    if (!v4_n_prog++)
        klog("[GPU3D] r600 v4: primer programa: vertices %u palabras (%u GPR, pila %u, %u atributos, %u PARAM), fragmentos %u palabras "
             "(%u GPR, pila %u, %u entradas%s)\n", p->vs.npal, p->vs.ngpr, p->vs.pilha, p->vs.natrib, p->vs.nparam, p->fs.npal, p->fs.ngpr,
             p->fs.pilha, p->fs.nparam, (p->fs.flags & R6V4_F_KILL) ? ", discard" : "");
    return G3D_OK;
}

/* La variante del sombreador de vértices para los formatos de este dibujo (n floats por atributo; constante = 4). */
static int v4_variante(unsigned id, const gpu3d_v4_des_t *d, uint32_t *mc)
{
    v4_prog_t *p = &v4p[id];
    uint32_t chave = 0;
    for (uint32_t k = 0; k < p->vs.natrib; k++) chave |= (uint32_t)((d->at[k].ativo ? d->at[k].comps : 4u) - 1u) << (2 * k);
    v4_relogio++;
    for (int k = 0; k < V4_VARIANTES; k++)
        if (p->var[k].usado && p->var[k].chave == chave) { p->var[k].uso = v4_relogio; *mc = p->var[k].mc; return G3D_OK; }
    int l = -1;
    for (int k = 0; k < V4_VARIANTES && l < 0; k++) if (!p->var[k].usado) l = k;
    if (l < 0) {
        l = 0;
        for (int k = 1; k < V4_VARIANTES; k++) if (p->var[k].uso < p->var[l].uso) l = k;
        if (r3_ocioso() != G3D_OK) return G3D_FALHA;
        g3d_vbmonte_soltar(&v4_mprog, V4_SLOT_VAR(id, l));
        p->var[l].usado = 0;
    }
    uint32_t n = p->vs.npal;
    if (n > sizeof v4_tmp / 4) return G3D_NAO;
    memcpy(v4_tmp, p->vs_cod, n * 4u);
    for (uint32_t k = 0; k < p->vs.natrib; k++)
        if (p->vs.vtx_pal[k] != 0xFFFFu) r6v4_vtx_formato(&v4_tmp[p->vs.vtx_pal[k]], (int)((chave >> (2 * k)) & 3u) + 1);
    if (!g3d_vbmonte_criar(&v4_mprog, V4_SLOT_VAR(id, l), n * 4u + 256u)) return G3D_NAO;
    uint32_t m = v4_mc_prog(V4_SLOT_VAR(id, l));
    if (!r3_escrever(m, (const uint8_t *)v4_tmp, n * 4u)) { g3d_vbmonte_soltar(&v4_mprog, V4_SLOT_VAR(id, l)); return G3D_NAO; }
    p->var[l] = (v4_var_t){ 1, chave, m, v4_relogio };
    v4_n_var++;
    v4_sh_sujo = true;
    *mc = m;
    return G3D_OK;
}

/* ------------------------------------------------------------------ recursos */

static void v4_disp(const v4_rec_t *x, r6v4_tex_t *t)
{
    r6v4_tex_disposicao(t, x->larg, x->alt, x->niveis, x->tipo == G3D4_R_CUBO ? 6 : 1, alin_passo, v4_grupo());
}
static int v4_alt_buf(int alt) { return (alt + 7) & ~7; }

static int v4_recurso(const gpu3d_v4_rec_t *g)
{
    VIGIA_MARCO();   /* D493 */
    if (!cp_ligado) return G3D_FALHA;
    v4_rec_t *x = &v4r[g->id];
    if (x->usado) {
        if (r3_ocioso() != G3D_OK) return G3D_FALHA;   /* que la GPU no lo esté usando */
        g3d_vbmonte_soltar(&v4_mres, (int)g->id);
        if (v4_alvo_cor == (int)g->id) v4_alvo_cor = 0;
        if (v4_alvo_ze == (int)g->id) v4_alvo_ze = 0;
        memset(x, 0, sizeof *x);
    }
    if (!g->larg) return G3D_OK;
    if (g->larg > V4_LADO || g->alt > V4_LADO) return G3D_NAO;
    int r = v4_preparar();
    if (r != G3D_OK) return r;
    v4_rec_t n = { 1, (uint8_t)g->tipo, (uint8_t)g->zbits, (uint8_t)g->estencil, (uint16_t)g->larg, (uint16_t)g->alt,
                   (uint16_t)(g->tipo == G3D4_R_ZE ? 1 : g->niveis), 0, 0 };
    uint32_t bytes;
    if (g->tipo == G3D4_R_ZE) {
        if (g->estencil && g->zbits != 24) return G3D_NAO;   /* el esténcil va con el Z de 24 (DEPTH_8_24) */
        bytes = (uint32_t)r63d_passo((int)g->larg, alin_passo) * (uint32_t)v4_alt_buf((int)g->alt) * 4u;
    } else {
        r6v4_tex_t t;
        v4_disp(&n, &t);
        bytes = t.total;
        uint32_t cb = t.passo[0] * (uint32_t)v4_alt_buf((int)g->alt) * 4u;   /* la superficie de color, si se dibuja en él */
        if (cb > bytes) bytes = cb;
    }
    if (!g3d_vbmonte_criar(&v4_mres, (int)g->id, bytes + V4_ALIN)) return G3D_NAO;
    n.mc = ((uint32_t)v4_bres.gpu + v4_mres.off[g->id] + V4_ALIN - 1u) & ~(V4_ALIN - 1u);
    n.bytes = bytes;
    n.tc_sujo = 1;
    *x = n;
    return G3D_OK;
}

/* Escribe filas de la RAM (ya comprobada) en la VRAM: «nf» filas de «bf» bytes, en gpu0 + j * passo_d. */
static bool v4_esc_filas(uint32_t gpu0, uint32_t passo_d, const uint8_t *src, int32_t passo_s, uint32_t bf, uint32_t nf)
{
    if (passo_d == bf && passo_s == (int32_t)bf) return r3_escrever(gpu0, src, bf * nf);
    for (uint32_t j = 0; j < nf; j++)
        if (!r3_escrever(gpu0 + j * passo_d, src + (int32_t)j * passo_s, bf)) return false;
    return true;
}

static int v4_subir(const gpu3d_v4_subir_t *s)
{
    VIGIA_MARCO();   /* D493 */
    if (!cp_ligado) return G3D_FALHA;
    v4_rec_t *x = &v4r[s->id];
    if (!x->usado || x->tipo == G3D4_R_ZE || s->nivel >= x->niveis || s->face >= (x->tipo == G3D4_R_CUBO ? 6u : 1u)) return G3D_NAO;
    r6v4_tex_t t;
    v4_disp(x, &t);
    if (s->x + s->larg > t.larg[s->nivel] || s->y + s->alt > t.alt[s->nivel]) return G3D_NAO;
    if (r3_ocioso() != G3D_OK) return G3D_FALHA;
    uint32_t passo = t.passo[s->nivel] * 4u;
    uint32_t base = x->mc + t.off[s->nivel] + s->face * t.face_bytes[s->nivel] + s->y * passo + s->x * 4u;
    const uint8_t *src = (const uint8_t *)(uintptr_t)s->dados;
    int32_t ps = (int32_t)s->passo;
    if (s->invertir) { src += (s->alt - 1u) * s->passo; ps = -ps; }
    if (!v4_esc_filas(base, passo, src, ps, s->larg * 4u, s->alt)) return G3D_NAO;
    x->tc_sujo = 1;
    v4_n_sub++;
    v4_kb += (s->larg * s->alt * 4u) >> 10;
    return G3D_OK;
}

/* Lee filas de la VRAM a la RAM del programa (la ventana móvil, sin caché, de 4 MB en 4 MB). */
static bool v4_ler_filas(uint32_t gpu0, uint32_t passo_o, uint8_t *dest, int32_t passo_d, uint32_t bf, uint32_t nf)
{
    if (!jmovel) jmovel = janela_reservar(JMOVEL_BYTES);
    if (!jmovel || passo_o > (2u << 20)) return false;
    bool sse2 = (fpu_recursos() & CPU_SSE2) != 0;
    uint32_t j = 0;
    while (j < nf) {
        uint32_t fis = tela.fb_fisico + zona_off + (gpu0 + j * passo_o - mc_zona), dentro = fis & 0xFFFu;
        uint32_t filas = ((4u << 20) - dentro) / passo_o;
        if (!filas) filas = 1;
        if (filas > nf - j) filas = nf - j;
        uint32_t pags = (dentro + (filas - 1u) * passo_o + bf + 4095u) >> 12;
        for (uint32_t i = 0; i < pags; i++) {
            janela_soltar(jmovel + i * 4096u);
            janela_pagina(jmovel + i * 4096u, (fis & ~0xFFFu) + i * 4096u, PG_PCD | PG_PWT);
        }
        for (uint32_t q = 0; q < filas; q++) {
            const volatile uint8_t *o = (const volatile uint8_t *)(jmovel + dentro + q * passo_o);
            uint8_t *d = dest + (int32_t)(j + q) * passo_d;
            if (sse2 && fpu_kernel_inicio()) { sse2_copiar(d, (const void *)o, bf); fpu_kernel_fim(); }
            else for (uint32_t i = 0; i < bf; i += 4) *(uint32_t *)(d + i) = *(const volatile uint32_t *)(o + i);
        }
        j += filas;
    }
    return true;
}

static int v4_ler(const gpu3d_v4_ler_t *l)
{
    VIGIA_MARCO();   /* D493 */
    if (!cp_ligado) return G3D_FALHA;
    v4_rec_t *x = &v4r[l->rec];
    if (!x->usado || x->tipo == G3D4_R_ZE || x->tipo == G3D4_R_CUBO) return G3D_NAO;
    r6v4_tex_t t;
    v4_disp(x, &t);
    if (l->x + l->larg > t.larg[0] || l->y + l->alt > t.alt[0]) return G3D_NAO;
    pendente = true;                             /* lo dibujado, a la VRAM (la valla vacía la caché de color) */
    if (r3_esperar(0, GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
    uint32_t passo = t.passo[0] * 4u, ini = x->mc + l->y * passo, bytes = l->alt * passo;
    uint8_t *dest = (uint8_t *)(uintptr_t)l->dest;
    if (gart.ligada && bytes <= GART_RAM) {
        /* D406: la GPU copia las filas a la RAM (CP_DMA) y la CPU las lee con caché */
        if (!gart_copiar(ini, (uint32_t)gart.ini, bytes)) return G3D_FALHA;
        const uint8_t *o = (const uint8_t *)(uintptr_t)gart.ram;
        for (uint32_t j = 0; j < l->alt; j++) memcpy(dest + (int32_t)j * l->passo, o + j * passo + l->x * 4u, l->larg * 4u);
        v4_n_gart++;
    } else if (!v4_ler_filas(ini + l->x * 4u, passo, dest, l->passo, l->larg * 4u, l->alt)) return G3D_NAO;
    v4_n_ler++;
    return G3D_OK;
}

/* ------------------------------------------------------------------ dibujar */

/* El destino (color y, si hay, Z/esténcil) en la cola; si cambia, lo dibujado en el anterior se vacía antes (puede
 * usarse como textura). cur_cor/cur_z apuntan a él para las vallas (submeter). */
static bool v4_alvo_por(r6_lote_t *l, int ic, int iz)
{
    v4_rec_t *c = &v4r[ic], *z = iz ? &v4r[iz] : NULL;
    if (!c->usado || c->tipo == G3D4_R_ZE || c->tipo == G3D4_R_CUBO) return false;
    if (z && (!z->usado || z->tipo != G3D4_R_ZE || z->larg != c->larg || z->alt != c->alt)) return false;
    if (v4_alvo_cor && (v4_alvo_cor != ic || v4_alvo_ze != iz)) {
        r63d_p(l, R63D_PKT3(R63D_IT_EVENT_WRITE, 1));
        r63d_p(l, 0x16);                                        /* vaciar e invalidar las cachés de color y Z */
        if (v4r[v4_alvo_cor].usado) r6v4_sync(l, R6V4_SYNC_CB, v4r[v4_alvo_cor].mc, v4r[v4_alvo_cor].bytes);
        if (v4_alvo_ze && v4r[v4_alvo_ze].usado) r6v4_sync(l, R6V4_SYNC_DB, v4r[v4_alvo_ze].mc, v4r[v4_alvo_ze].bytes);
    }
    int passo = r63d_passo(c->larg, alin_passo);
    r63d_alvo_modo(l, c->mc, z ? z->mc : 0, passo, v4_alt_buf(c->alt), c->larg, c->alt, z ? z->zbits : 0, R63D_PRECISA_SBU(familia), 0);
    v4_alvo_cor = ic; v4_alvo_ze = iz;
    c->tc_sujo = 1;                                             /* lo que se dibuje en él, para cuando se muestree */
    v4_gcor = (g3d_buffer_t){ true, G3D_BUF_ALVO, c->mc, c->bytes, NULL, (uint32_t)passo * 4u, c->larg, c->alt, 32 };
    v4_gz = (g3d_buffer_t){ z != NULL, G3D_BUF_Z, z ? z->mc : 0, z ? z->bytes : 0, NULL, 0, 0, 0, 0 };
    cur_cor = &v4_gcor; cur_z = &v4_gz;
    return true;
}

/* Lo que v1-v3 dan por puesto deja de valer tras un dibujo v4. */
static void v4_posto(void)
{
    modo_sh = 4;
    est_valido = false; e3_valido = false; t3_valido = false;
    sh_atual = -1; ps_posto = -1; vs3_posto = -1;
    pendente = true;
}

/* Un trozo del anillo de vértices (alineado a 16 bytes); al llenarse, se espera a la GPU y vuelve a empezar. */
static int v4_anel(uint32_t bytes, uint32_t *mc)
{
    bytes = (bytes + 15u) & ~15u;
    if (bytes > V4_VB_BYTES) return G3D_NAO;
    if (v4_vb_pos + bytes > V4_VB_BYTES) {
        if (r3_ocioso() != G3D_OK) return G3D_FALHA;
        v4_vb_pos = 0;
        v4_n_voltas++;
    }
    *mc = (uint32_t)v4_bvb.gpu + v4_vb_pos;
    v4_vb_pos += bytes;
    return G3D_OK;
}

static bool v4_consts(r6_lote_t *l, bool vs, uint32_t ptr, uint32_t n)
{
    uint32_t *cache = vs ? v4_cvs : v4_cfs, *nc = vs ? &v4_ncvs : &v4_ncfs;
    if (!n) return true;
    if (!usuario_ok((const void *)(uintptr_t)ptr, n * 16u, false)) return false;
    const uint32_t *u = (const uint32_t *)(uintptr_t)ptr;
    if (v4_c_ok && *nc >= n && !memcmp(cache, u, n * 16u)) return true;
    memcpy(cache, u, n * 16u);
    if (n > *nc || !v4_c_ok) *nc = n;
    r63d_regs(l, vs ? R63D_ALU_CONST_VS : 0x30000u, cache, (int)(n * 4u));
    return true;
}

static int v4_desenhar(const gpu3d_v4_des_t *du)
{
    VIGIA_MARCO();   /* D493 */
    if (!cp_ligado || !v4_pronto) return G3D_FALHA;
    static gpu3d_v4_des_t D;
    D = *du;                                     /* copia: el programa no puede cambiarla a mitad (se vuelve a comprobar) */
    const gpu3d_v4_des_t *d = &D;
    if (d->programa >= G3D4_PROGRAMAS || !v4p[d->programa].usado || d->alvo_cor >= G3D4_RECURSOS || d->alvo_ze >= G3D4_RECURSOS ||
        d->modo > G3D4_PRIM_LEQUE || d->modo < G3D4_PRIM_TRIANGULOS || !d->n || !d->nverts) return G3D_NAO;
    v4_prog_t *p = &v4p[d->programa];
    if (d->natrib != p->vs.natrib || d->namostras[0] != p->vs.namost || d->namostras[1] != p->fs.namost ||
        d->nunif[0] > G3D4_UNIF_MAX || d->nunif[1] > G3D4_UNIF_MAX) return G3D_NAO;
    if (d->tipo_ind && d->tipo_ind != 2 && d->tipo_ind != 4) return G3D_NAO;
    /* las texturas: que existan y sean del tipo que espera el sampler */
    for (int et = 0; et < 2; et++) {
        const r6v4_cab_t *h = et ? &p->fs : &p->vs;
        for (uint32_t i = 0; i < d->namostras[et]; i++) {
            uint32_t rec = d->am[et][i].rec;
            if (!rec || rec >= G3D4_RECURSOS || !v4r[rec].usado || v4r[rec].tipo == G3D4_R_ZE) return G3D_NAO;
            if ((v4r[rec].tipo == G3D4_R_CUBO) != (h->amost_cubo[i] != 0)) return G3D_NAO;
        }
    }
    /* los vértices y los índices al anillo (los atributos que comparten búfer, una vez) */
    uint32_t total = d->tipo_ind ? d->n * d->tipo_ind + 16u : 0u, span[G3D4_ATRIBS], mc_at[G3D4_ATRIBS], passo_at[G3D4_ATRIBS];
    int igual[G3D4_ATRIBS];
    for (uint32_t k = 0; k < d->natrib; k++) {
        const gpu3d_v4_atrib_t *a = &d->at[k];
        igual[k] = -1;
        if (!a->ativo) { span[k] = d->nverts * 16u; passo_at[k] = 16; total += span[k] + V4_PAD + 16u; continue; }
        if (a->comps < 1 || a->comps > 4 || a->passo < a->comps * 4u || (a->passo & 3u) || (a->dados & 3u)) return G3D_NAO;
        span[k] = (d->nverts - 1u) * a->passo + a->comps * 4u;
        passo_at[k] = a->passo;
        if (!usuario_ok((const void *)(uintptr_t)a->dados, span[k], false)) return G3D_NAO;
        for (uint32_t j = 0; j < k && igual[k] < 0; j++) {
            const gpu3d_v4_atrib_t *b = &d->at[j];
            if (b->ativo && igual[j] < 0 && b->passo == a->passo && a->dados >= b->dados && a->dados + span[k] <= b->dados + span[j])
                igual[k] = (int)j;
        }
        if (igual[k] < 0) total += span[k] + V4_PAD + 16u;
    }
    if (d->tipo_ind && !usuario_ok((const void *)(uintptr_t)d->indices, d->n * d->tipo_ind, false)) return G3D_NAO;
    if (total > V4_VB_BYTES) return G3D_NAO;
    uint32_t mc_vs;
    int r = v4_variante(d->programa, d, &mc_vs);
    if (r != G3D_OK) return r;
    if (v4_vb_pos + ((total + 15u) & ~15u) > V4_VB_BYTES) { if (r3_ocioso() != G3D_OK) return G3D_FALHA; v4_vb_pos = 0; v4_n_voltas++; }
    uint32_t mc0 = 0, usado0 = v4_vb_pos;
    for (uint32_t k = 0; k < d->natrib; k++) {
        const gpu3d_v4_atrib_t *a = &d->at[k];
        if (igual[k] >= 0) { mc_at[k] = mc_at[igual[k]] + (a->dados - d->at[igual[k]].dados); continue; }
        if ((r = v4_anel(span[k] + V4_PAD, &mc_at[k])) != G3D_OK) return r;
        if (!mc0) mc0 = mc_at[k];
        if (a->ativo) { if (!r3_escrever(mc_at[k], (const uint8_t *)(uintptr_t)a->dados, span[k])) return G3D_NAO; }
        else {
            uint32_t q[64];
            for (int i = 0; i < 64; i++) q[i] = a->cte[i & 3];
            for (uint32_t o = 0; o < span[k]; o += 256u)
                if (!r3_escrever(mc_at[k] + o, (const uint8_t *)q, span[k] - o > 256u ? 256u : span[k] - o)) return G3D_NAO;
        }
    }
    uint32_t mc_idx = 0;
    if (d->tipo_ind) {
        if ((r = v4_anel(d->n * d->tipo_ind, &mc_idx)) != G3D_OK) return r;
        if (!mc0) mc0 = mc_idx;
        if (!r3_escrever(mc_idx, (const uint8_t *)(uintptr_t)d->indices, d->n * d->tipo_ind)) return G3D_NAO;
    }
    uint32_t bytes_vb = v4_vb_pos - usado0;
    /* las órdenes */
    r6_lote_t l;
    r63d_lote(&l, v4_lote, (int)(sizeof v4_lote / sizeof v4_lote[0]));
    if (modo_sh != 4) v4_c_ok = false;           /* v3 usa las mismas constantes de vértices */
    if (!v4_alvo_por(&l, (int)d->alvo_cor, (int)d->alvo_ze)) return G3D_NAO;
    if (v4_sh_sujo) { r6v4_sync(&l, R6V4_SYNC_SH, (uint32_t)v4_bprog.gpu, V4_PROG_HEAP); v4_sh_sujo = false; }   /* código nuevo */
    r6v4_programas(&l, &p->vs, mc_vs, &p->fs, p->mc_fs);
    if (!v4_consts(&l, true, d->unif[0], d->nunif[0]) || !v4_consts(&l, false, d->unif[1], d->nunif[1])) return G3D_NAO;
    v4_c_ok = true;
    for (int et = 0; et < 2; et++)
        for (uint32_t i = 0; i < d->namostras[et]; i++) {
            const gpu3d_v4_amostra_t *a = &d->am[et][i];
            v4_rec_t *x = &v4r[a->rec];
            r6v4_tex_t t;
            v4_disp(x, &t);
            if (x->tc_sujo) { r6v4_sync(&l, R6V4_SYNC_TC, x->mc, x->bytes); x->tc_sujo = 0; }
            r6v4_textura(&l, et == 0, (int)i, x->mc, &t, x->tipo == G3D4_R_CUBO, a);
        }
    if (bytes_vb) r6v4_sync(&l, R63D_SEM_CACHE_VTX(familia) ? R6V4_SYNC_TC : R6V4_SYNC_VC, mc0, bytes_vb);
    /* el recurso cubre lo que lee la última lectura de 32 bytes (MEGA_FETCH): el relleno del anillo detrás de cada trozo */
    for (uint32_t k = 0; k < d->natrib; k++) r6v4_atrib(&l, (int)k, mc_at[k], span[k] + V4_PAD, d->at[k].ativo ? passo_at[k] : 16u);
    const v4_rec_t *c = &v4r[d->alvo_cor], *z = d->alvo_ze ? &v4r[d->alvo_ze] : NULL;
    r6v4_estado(&l, &d->e, c->larg, c->alt, z ? z->zbits : 0, z && z->est, familia == R63D_R600, (p->fs.flags & R6V4_F_KILL) != 0);
    ajustes_por(&l, G3D_AJ_DIBUJO);
    r6v4_desenhar(&l, d->modo, d->n, d->tipo_ind, mc_idx);
    if (l.cheio) {                               /* nada llegó a la cola: las invalidaciones quedan pendientes */
        v4_sh_sujo = true;
        for (int et = 0; et < 2; et++) for (uint32_t i = 0; i < d->namostras[et]; i++) v4r[d->am[et][i].rec].tc_sujo = 1;
        return G3D_NAO;
    }
    if (!emitir(&l)) { r3_detalle("al dibujar (v4)"); return G3D_FALHA; }
    v4_posto();
    if (!v4_n_des++)
        klog("[GPU3D] r600 v4: primer dibujo: %u %s, %u atributos, %u+%u texturas, destino %ux%u%s; %d palabras en la cola\n", d->n,
             d->tipo_ind ? "indices" : "vertices", d->natrib, d->namostras[0], d->namostras[1], c->larg, c->alt, z ? " con Z" : "", l.n);
    avisar();
    if (r3_dep & R3D_V4_SYNC) {
        int e = r3_esperar(0, 500);
        klog("[GPU3D] r600 v4 sinc: dibujo %u (programa %u, %u %s, modo %u): %s\n", v4_n_des, d->programa, d->n, d->tipo_ind ? "indices" : "vertices",
             d->modo, e == G3D_OK ? "bien" : "CUELGA");
        if (e != G3D_OK) { r3_detalle("al dibujar (v4)"); return G3D_FALHA; }
    }
    return G3D_OK;
}

static int v4_limpar(const gpu3d_v4_limpar_t *lp)
{
    VIGIA_MARCO();   /* D493 */
    if (!cp_ligado || !v4_pronto) return G3D_FALHA;
    if (!lp->alvo_cor || lp->alvo_cor >= G3D4_RECURSOS || lp->alvo_ze >= G3D4_RECURSOS) return G3D_NAO;
    const v4_rec_t *c = &v4r[lp->alvo_cor], *z = lp->alvo_ze ? &v4r[lp->alvo_ze] : NULL;
    bool mc = (lp->mascara & 1u) != 0, mz = (lp->mascara & 2u) && z, me = (lp->mascara & 4u) && z && z->est;
    if (!mc && !mz && !me) return G3D_OK;
    r6_lote_t l;
    r63d_lote(&l, v4_lote, 512);
    if (!v4_alvo_por(&l, (int)lp->alvo_cor, (int)lp->alvo_ze)) return G3D_NAO;
    /* un rectángulo que cubre el destino, en coordenadas de la pantalla, con el Z de glClearDepthf */
    uint32_t w = r63d_float(c->larg), h = r63d_float(c->alt), zf = r6v4_f_de_double(lp->z_lo, lp->z_hi);
    uint32_t q[16] = { 0, 0, zf, R63D_F_1, w, 0, zf, R63D_F_1, 0, h, zf, R63D_F_1, w, h, zf, R63D_F_1 };
    uint32_t mcv;
    int r = v4_anel(sizeof q + V4_PAD, &mcv);
    if (r != G3D_OK) return r;
    if (!r3_escrever(mcv, (const uint8_t *)q, sizeof q)) return G3D_NAO;
    if (v4_sh_sujo) { r6v4_sync(&l, R6V4_SYNC_SH, (uint32_t)v4_bprog.gpu, V4_PROG_HEAP); v4_sh_sujo = false; }
    r6v4_programas(&l, &v4_lim_vs, v4_lim_mc_vs, &v4_lim_fs, v4_lim_mc_fs);
    r63d_regs(&l, 0x30000u, lp->cor, 4);         /* la constante 0 de fragmentos: el color */
    v4_c_ok = false;
    r6v4_sync(&l, R63D_SEM_CACHE_VTX(familia) ? R6V4_SYNC_TC : R6V4_SYNC_VC, mcv, sizeof q);
    r6v4_atrib(&l, 0, mcv, sizeof q + V4_PAD, 16);
    r6v4_estado_limpar(&l, c->larg, c->alt, mc, mz, me, lp->est);
    r6v4_desenhar(&l, G3D4_PRIM_TIRA, 4, 0, 0);
    if (l.cheio) { v4_sh_sujo = true; return G3D_NAO; }
    if (!emitir(&l)) { r3_detalle("al limpiar (v4)"); return G3D_FALHA; }
    v4_posto();
    v4_n_lim++;
    avisar();
    return G3D_OK;
}

static void v4_soltar_tudo(void)
{
    VIGIA_MARCO();   /* D493 */
    bool algo = v4_pronto;
    for (int i = 0; i < G3D4_PROGRAMAS && !algo; i++) algo = v4p[i].usado;
    if (!algo) return;
    if (cp_ligado && r3_ocioso() != G3D_OK) klog("[GPU3D] r600 v4: la GPU no termino al soltar lo de v4\n");
    if (v4_n_des || v4_n_lim)
        klog("[GPU3D] r600 v4 (D491): %u dibujos, %u limpiezas, %u subidas (%u KB), %u lecturas (%u por la GART), %u programas "
             "(%u rechazados), %u variantes de vertices, %u vueltas del anillo\n", v4_n_des, v4_n_lim, v4_n_sub, v4_kb, v4_n_ler, v4_n_gart,
             v4_n_prog, v4_n_rech, v4_n_var, v4_n_voltas);
    for (int i = 0; i < G3D4_PROGRAMAS; i++) if (v4p[i].vs_cod) kfree(v4p[i].vs_cod);
    memset(v4p, 0, sizeof v4p); memset(v4r, 0, sizeof v4r);
    soltar(&v4_bprog); soltar(&v4_bvb); soltar(&v4_bres);
    v4_pronto = v4_c_ok = false; v4_vb_pos = 0; v4_alvo_cor = v4_alvo_ze = 0;
    v4_n_des = v4_n_lim = v4_n_sub = v4_kb = v4_n_ler = v4_n_gart = v4_n_prog = v4_n_rech = v4_n_var = v4_n_voltas = 0;
    cur_cor = dest_vaga >= 0 ? &b_tex[dest_vaga] : &b_cor;
    cur_z = dest_vaga >= 0 ? &b_zdest : &b_z;
    if (cp_ligado && modo_sh == 4 && alvo_l) {
        /* v1 vuelve a tener su destino y su estado (lo de v4 que v1 no pone, deshecho) */
        /* 96 palabras no bastaban (en el dv7, «un lote de ordenes no cupo» al cerrar cada sesión: v1 no recuperaba su estado
         * aquí y lo rehacía en su siguiente dibujo, sin su destino); como en por_estado, sitio de sobra */
        static uint32_t b[384];
        r6_lote_t l;
        r63d_lote(&l, b, 384);
        r6v4_sair(&l);
        r63d_spi(&l, 3);
        r63d_estado_v1(&l);
        if (dest_vaga < 0)
            r63d_alvo(&l, (uint32_t)b_cor.gpu, (uint32_t)b_z.gpu, alvo_passo, (alvo_a + 63) & ~63, alvo_l, alvo_a, alvo_zbits, R63D_PRECISA_SBU(familia));
        if (emitir(&l)) { modo_sh = 1; sh_atual = -1; ps_posto = -1; est_valido = false; e3_valido = false; pendente = true; }
    }
}

static const gpu3d_v4_driver_t r3_v4 = {   /* D493: con nombre, nunca por posición */
    .caps = v4_caps,
    .programa = v4_programa,
    .recurso = v4_recurso,
    .subir = v4_subir,
    .desenhar = v4_desenhar,
    .limpar = v4_limpar,
    .ler = v4_ler,
    .soltar_tudo = v4_soltar_tudo,
};
