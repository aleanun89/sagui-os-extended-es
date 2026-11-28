// SPDX-License-Identifier: GPL-2.0-or-later
/* gpu3d_intel9_v4.inc - gpu3d v4 (D518) en Intel Gen9 y Gen12: los sombreadores de SaguiGL 2.0 por las EU.
 *
 * Se incluye al final de gpu3d_intel9.c (usa su lote, su PPGTT y sus esperas). La libsgl traduce la RI de cada programa a
 * la ISA de las EU (userland/libsgl/sgl_intel.c, formato kernel/inc/intel_v4.h); aquí se comprueba entero sobre una copia
 * (i4v4_validar: solo las operaciones del traductor, todo dentro de g0-g127, mensajes al muestreador, a la URB o al RT
 * write, saltos dentro del programa) y se copia a la RAM de la región v4.
 *
 * Memoria: una región propia de la PPGTT (V4_GFX, 128 MB, tablas bajo demanda) en la que cada cosa (programa, recurso, el
 * anillo de 4 MB de atributos, índices y constantes de cada dibujo) son páginas seguidas de la RAM baja con el índice 4 del
 * PAT (WB en la LLC, como el destino de v1, D448). Antes de soltar, reutilizar o escribir algo que la GPU pueda leer, se
 * termina el lote (lote_terminar); el siguiente lote invalida el TLB y las cachés de texturas e instrucciones.
 *
 * Cada destino (color y Z/esténcil) es un lote: lote_abrir lo pone con quero_dest4 (v4_lote_cfg); cambiar de destino o
 * volver a v1-v3 cierra el lote. Cada dibujo pone su estado entero (i9_lote_desenho4). Limpiar es un dibujo de v1 en el
 * destino v4 (el sombreador de color, Z siempre, esténcil REPLACE).
 *
 * No se anuncia salvo «inicio fff0 1000000» en /sistema/conf/gpu3d-intel9.conf (sin probar en ninguna máquina); con
 * 2000000 además, cada dibujo se espera y se anota (intel9 v4 sinc). Aun anunciado, la libsgl hace su autoprueba contra la
 * CPU; una tanda que no termina apaga el 3D como siempre. */

#define FL_COM_V4     0x1000000u
#define FL_V4_SINC    0x2000000u
#define V4_GFX        0x20000000u
#define V4_PT_MAX     64u                       /* tablas de 2 MB: 128 MB */
#define V4_BYTES      (V4_PT_MAX << 21)
#define V4_ANEL_BYTES (4u << 20)
#define V4_SLOTS      (G3D4_RECURSOS + G3D4_PROGRAMAS + 1)
#define V4S_PROG(i)   (G3D4_RECURSOS + (int)(i))
#define V4S_ANEL      (G3D4_RECURSOS + G3D4_PROGRAMAS)
#define V4_PAD        256u                      /* relleno tras cada sombreador (la precarga de instrucciones) */

typedef struct { uint32_t off, pag, fis; } v4bloco_t;   /* pag 0: libre; fis = puntero (RAM baja) */
typedef struct {
    uint8_t  usado, tipo, zbits, est, niveis;
    uint16_t larg, alt;
    uint32_t passo, qpitch;                     /* color y texturas */
    uint32_t z_passo, e_passo, e_off;           /* Z/esténcil: el Z al principio, el esténcil en e_off */
} v4r_t;
typedef struct { bool usado; i4v4_cab_t vs, fs; uint32_t off_fs; } v4p_t;

static v4bloco_t v4b[V4_SLOTS];
static uint32_t  v4_pt[V4_PT_MAX];
static v4r_t     v4r[G3D4_RECURSOS];
static v4p_t     v4p[G3D4_PROGRAMAS];
static uint32_t  v4_anel_pos, v4_dcor, v4_dze;
static bool      v4_anunciado;
static uint32_t  v4_n_des, v4_n_lim, v4_n_sub, v4_n_ler, v4_n_prog, v4_n_rech, v4_n_voltas, v4_n_nao;
static char      v4_mot[96];

static uint32_t v4_gfx(int s) { return V4_GFX + v4b[s].off; }
static uint8_t *v4_cpu(int s) { return (uint8_t *)(uintptr_t)v4b[s].fis; }

/* Que la GPU no use nada (lo que va a cambiar puede estar en el lote abierto o en la GPU). */
static int v4_ocioso(void)
{
    if (!ligado) return G3D_FALHA;
    if (!(pendente || lote_aberto)) return G3D_OK;
    return lote_terminar(GPU3D_PRAZO_MS, "v4") ? G3D_OK : G3D_FALHA;
}

static bool v4_pte(uint32_t off, uint32_t valor)
{
    uint32_t j = off >> 21, e = (off >> 12) & 511u;
    uint32_t *t = (uint32_t *)(uintptr_t)v4_pt[j];
    if (!t) return false;
    t[2u * e] = valor; t[2u * e + 1u] = 0;
    return true;
}

static void v4_soltar_bloco(int s)
{
    v4bloco_t *b = &v4b[s];
    if (!b->pag) return;
    for (uint32_t k = 0; k < b->pag; k++) v4_pte(b->off + k * 4096u, 0);
    for (uint32_t j = b->off >> 21; j <= (b->off + b->pag * 4096u - 1u) >> 21; j++) if (v4_pt[j]) cache_vaciar((const void *)(uintptr_t)v4_pt[j], 4096u);
    tlb_pendente = true;
    if (!travado) memfisica_liberar_seguidas(b->fis, b->pag);   /* tras un cuelgue la GPU podría escribirlas todavía */
    memset(b, 0, sizeof *b);
}

/* Páginas seguidas de RAM mapeadas en la región v4 (el primer hueco libre); a cero. La GPU no puede estar usando nada. */
static bool v4_alocar(int s, uint32_t bytes)
{
    uint32_t pag = (bytes + 4095u) >> 12;
    if (!pag || pag > (V4_BYTES >> 12)) return false;
    uint32_t ini = 0;
    for (;;) {
        uint32_t fim = ini + pag * 4096u;
        if (fim > V4_BYTES || fim < ini) return false;
        int col = -1;
        for (int k = 0; k < V4_SLOTS && col < 0; k++)
            if (v4b[k].pag && v4b[k].off < fim && ini < v4b[k].off + v4b[k].pag * 4096u) col = k;
        if (col < 0) break;
        ini = v4b[col].off + v4b[col].pag * 4096u;
    }
    volatile uint32_t *pd = zw(Z_PPGTT + 2u * 4096u);
    for (uint32_t j = ini >> 21; j <= (ini + pag * 4096u - 1u) >> 21; j++) {
        if (v4_pt[j]) continue;
        uint32_t t = memfisica_alocar();
        if (!t) return false;
        memset((void *)(uintptr_t)t, 0, 4096u);
        cache_vaciar((const void *)(uintptr_t)t, 4096u);
        v4_pt[j] = t;
        uint32_t lo = 0, hi = 0;
        intel_ppgtt_entrada(t, &lo, &hi);
        pd[2u * ((V4_GFX >> 21) + j) + 1u] = hi;
        pd[2u * ((V4_GFX >> 21) + j)] = lo;
    }
    uint32_t f = memfisica_alocar_seguidas(pag);
    if (!f) return false;
    memset((void *)(uintptr_t)f, 0, pag * 4096u);
    cache_vaciar((const void *)(uintptr_t)f, pag * 4096u);
    for (uint32_t k = 0; k < pag; k++) v4_pte(ini + k * 4096u, (f + k * 4096u) | PTE_PAT4);
    for (uint32_t j = ini >> 21; j <= (ini + pag * 4096u - 1u) >> 21; j++) cache_vaciar((const void *)(uintptr_t)v4_pt[j], 4096u);
    tlb_pendente = true;
    v4b[s] = (v4bloco_t){ ini, pag, f };
    return true;
}

static void v4_soltar_memoria(void)
{
    for (int s = 0; s < V4_SLOTS; s++) v4_soltar_bloco(s);
    volatile uint32_t *pd = mmio ? zw(Z_PPGTT + 2u * 4096u) : NULL;
    for (uint32_t j = 0; j < V4_PT_MAX; j++) {
        if (!v4_pt[j]) continue;
        if (pd) { pd[2u * ((V4_GFX >> 21) + j)] = 0; pd[2u * ((V4_GFX >> 21) + j) + 1u] = 0; }
        if (!travado) memfisica_liberar(v4_pt[j]);
        v4_pt[j] = 0;
    }
    tlb_pendente = true;
    memset(v4r, 0, sizeof v4r); memset(v4p, 0, sizeof v4p);
    v4_anel_pos = 0;
}

/* El destino del lote v4 (lo llama lote_abrir con quero_dest4). */
static bool v4_lote_cfg(i9_lote_cfg_t *c)
{
    const v4r_t *cr = &v4r[v4_dcor], *z = v4_dze ? &v4r[v4_dze] : NULL;
    if (!cr->usado || !v4b[v4_dcor].pag) return false;
    c->cor = v4_gfx((int)v4_dcor); c->cor_passo = cr->passo; c->larg = cr->larg; c->alt = cr->alt;
    c->cor_mocs = (uint8_t)MOCS_RAM;
    c->z = 0; c->z_passo = 0; c->zbits = 24; c->est = 0; c->est_passo = 0;
    if (z) {
        c->z = v4_gfx((int)v4_dze); c->z_passo = z->z_passo; c->zbits = z->zbits;
        if (z->est) { c->est = c->z + z->e_off; c->est_passo = z->e_passo; }
    }
    return true;
}

static int v4_caps(gpu3d_v4_caps_t *c)
{
    if (!ligado) return G3D_FALHA;
    bool sim = (flags & FL_COM_V4) && (gen == 9 || gen == 12) && zona_gfx + zona_bytes <= V4_GFX;   /* la región v4, libre */
    if (!v4_anunciado) {
        v4_anunciado = true;
        klog("[GPU3D] intel9 v4 (D518): %s\n", sim ? "anunciado, Gen%d (EXPERIMENTAL; la libsgl hara su autoprueba contra la CPU)" :
             "sin anunciar (\"inicio fff0 1000000\" en /sistema/conf/gpu3d-intel9.conf lo pide; EXPERIMENTAL)", gen);
    }
    if (!sim) return G3D_NAO;
    c->bits = G3D4_C_ESTENCIL | G3D4_C_CUBO;
    c->max_lado = MAX_LADO;
    c->max_bytes = G3D4_BYTES_MAX;
    c->formato = G3D4_FMT_INTEL;
    c->formato_info = (uint32_t)gen;
    return G3D_OK;
}

/* ------------------------------------------------------------------ programas */
static int v4_programa(unsigned id, const char *vs, unsigned nvs, const char *fs, unsigned nfs)
{
    if (!ligado) return G3D_FALHA;
    if (id >= G3D4_PROGRAMAS) return G3D_NAO;
    if (v4p[id].usado || v4b[V4S_PROG(id)].pag) {
        if (v4_ocioso() != G3D_OK) return G3D_FALHA;
        v4_soltar_bloco(V4S_PROG(id));
        memset(&v4p[id], 0, sizeof v4p[id]);
    }
    if (!vs) return G3D_OK;
    /* copia a la memoria del kernel antes de comprobar (otro hilo del programa podría cambiarla después) */
    uint8_t *cv = kmalloc(nvs), *cf = kmalloc(nfs);
    if (!cv || !cf) { if (cv) kfree(cv); if (cf) kfree(cf); return G3D_NAO; }
    memcpy(cv, vs, nvs); memcpy(cf, fs, nfs);
    char m[80];
    bool ok = i4v4_validar(cv, nvs, 0, gen, m, sizeof m);
    if (ok) ok = i4v4_validar(cf, nfs, 1, gen, m, sizeof m);
    if (ok) {
        const i4v4_cab_t *hv = (const i4v4_cab_t *)cv, *hf = (const i4v4_cab_t *)cf;
        if (hv->nranuras > 10u || hf->nvary > 8u) { ok = false; snformatar(m, sizeof m, "demasiadas ranuras de la VUE"); }
    }
    if (!ok) {
        if (v4_n_rech++ < 8) klog("[GPU3D] intel9 v4: programa %u rechazado al comprobarlo: %s\n", id, m);
        kfree(cv); kfree(cf);
        return G3D_NAO;
    }
    v4p_t *p = &v4p[id];
    memcpy(&p->vs, cv, sizeof p->vs);
    memcpy(&p->fs, cf, sizeof p->fs);
    uint32_t bv = p->vs.ninst * 16u, bfs = p->fs.ninst * 16u;
    p->off_fs = (bv + V4_PAD + 63u) & ~63u;
    if (v4_ocioso() != G3D_OK) { kfree(cv); kfree(cf); return G3D_FALHA; }
    if (!v4_alocar(V4S_PROG(id), p->off_fs + bfs + V4_PAD)) { memset(p, 0, sizeof *p); kfree(cv); kfree(cf); return G3D_NAO; }
    uint8_t *d = v4_cpu(V4S_PROG(id));
    memcpy(d, cv + sizeof p->vs, bv);
    memcpy(d + p->off_fs, cf + sizeof p->fs, bfs);
    cache_vaciar(d, p->off_fs + bfs);
    kfree(cv); kfree(cf);
    p->usado = true;
    if (!v4_n_prog++)
        klog("[GPU3D] intel9 v4: primer programa: vertices %u instrucciones (%u constantes, %u atributos, %u ranuras), fragmentos %u "
             "(%u constantes, %u varyings, %u samplers%s) en la grafica %x\n", p->vs.ninst, p->vs.npush, p->vs.natrib, p->vs.nranuras,
             p->fs.ninst, p->fs.npush, p->fs.nvary, p->fs.namost, (p->fs.flags & I4V4_F_KILL) ? ", discard" : "", v4_gfx(V4S_PROG(id)));
    return G3D_OK;
}

/* ------------------------------------------------------------------ recursos */
static int v4_recurso(const gpu3d_v4_rec_t *g)
{
    if (!ligado) return G3D_FALHA;
    v4r_t *x = &v4r[g->id];
    if (v4_ocioso() != G3D_OK) return G3D_FALHA;
    if (x->usado || v4b[g->id].pag) { v4_soltar_bloco((int)g->id); memset(x, 0, sizeof *x); }
    if (!g->larg) return G3D_OK;
    if (g->larg > MAX_LADO || g->alt > MAX_LADO) return G3D_NAO;
    v4r_t n;
    memset(&n, 0, sizeof n);
    n.usado = 1; n.tipo = (uint8_t)g->tipo; n.larg = (uint16_t)g->larg; n.alt = (uint16_t)g->alt;
    n.niveis = (uint8_t)(g->tipo == G3D4_R_TEX2D || g->tipo == G3D4_R_CUBO ? g->niveis : 1);
    uint32_t bytes;
    if (g->tipo == G3D4_R_ZE) {
        n.zbits = (uint8_t)g->zbits; n.est = (uint8_t)(g->estencil != 0);
        n.z_passo = i9_passo_z((int)g->larg, n.zbits);
        bytes = n.z_passo * i9_alt_z((int)g->alt);
        if (n.est) {
            n.e_off = (bytes + 4095u) & ~4095u;
            n.e_passo = gen >= 12 ? i9_passo_est12((int)g->larg) : i9_passo_est((int)g->larg);
            bytes = n.e_off + (gen >= 12 ? n.e_passo * i9_alt_est12((int)g->alt) : n.e_passo * i9_alt_est((int)g->alt) / 2u);
        }
    } else if (g->tipo == G3D4_R_ALVO) {
        n.passo = i9_passo_cor((int)g->larg); n.qpitch = ((uint32_t)g->alt + 3u) & ~3u;
        bytes = n.passo * n.qpitch;
    } else {
        i4_tex_disposicao((int)g->larg, (int)g->alt, n.niveis, &n.passo, &n.qpitch);
        bytes = n.passo * n.qpitch * (g->tipo == G3D4_R_CUBO ? 6u : 1u);
    }
    if (!v4_alocar((int)g->id, bytes)) return G3D_NAO;
    *x = n;
    return G3D_OK;
}

/* El byte del texel (x, y) del nivel y la cara de un recurso de color. */
static uint32_t v4_texel(const v4r_t *x, unsigned nivel, unsigned face, unsigned px, unsigned py)
{
    int mx = 0, my = 0;
    if (x->tipo != G3D4_R_ALVO) i9_mip_pos(x->larg, x->alt, (int)nivel, &mx, &my);
    return (face * x->qpitch + (uint32_t)my + py) * x->passo + ((uint32_t)mx + px) * 4u;
}
static uint32_t v4_lado(int w, unsigned l) { w >>= l; return w < 1 ? 1u : (uint32_t)w; }

static int v4_subir(const gpu3d_v4_subir_t *s)
{
    if (!ligado) return G3D_FALHA;
    v4r_t *x = &v4r[s->id];
    if (!x->usado || x->tipo == G3D4_R_ZE || s->nivel >= x->niveis || s->face >= (x->tipo == G3D4_R_CUBO ? 6u : 1u)) return G3D_NAO;
    if (s->x + s->larg > v4_lado(x->larg, s->nivel) || s->y + s->alt > v4_lado(x->alt, s->nivel)) return G3D_NAO;
    if (v4_ocioso() != G3D_OK) return G3D_FALHA;
    uint8_t *base = v4_cpu((int)s->id);
    const uint8_t *src = (const uint8_t *)(uintptr_t)s->dados;
    int32_t ps = (int32_t)s->passo;
    if (s->invertir) { src += (s->alt - 1u) * s->passo; ps = -ps; }
    for (uint32_t j = 0; j < s->alt; j++)
        memcpy(base + v4_texel(x, s->nivel, s->face, s->x, s->y + j), src + (int32_t)j * ps, s->larg * 4u);
    v4_n_sub++;
    return G3D_OK;
}

static int v4_ler(const gpu3d_v4_ler_t *l)
{
    if (!ligado) return G3D_FALHA;
    v4r_t *x = &v4r[l->rec];
    if (!x->usado || x->tipo == G3D4_R_ZE || x->tipo == G3D4_R_CUBO) return G3D_NAO;
    if (l->x + l->larg > x->larg || l->y + l->alt > x->alt) return G3D_NAO;
    if (v4_ocioso() != G3D_OK) return G3D_FALHA;   /* lo dibujado, fuera de la caché de color (el cierre del lote) */
    const uint8_t *o = v4_cpu((int)l->rec);
    uint8_t *dest = (uint8_t *)(uintptr_t)l->dest;
    for (uint32_t j = 0; j < l->alt; j++) memcpy(dest + (int32_t)j * l->passo, o + v4_texel(x, 0, 0, l->x, l->y + j), l->larg * 4u);
    v4_n_ler++;
    return G3D_OK;
}

/* ------------------------------------------------------------------ dibujar */

/* Un trozo del anillo (alineado a 64 bytes); al llenarse, se termina todo y vuelve a empezar. */
static int v4_anel(uint32_t bytes, uint32_t *gfx, uint8_t **cpu)
{
    bytes = (bytes + 63u) & ~63u;
    if (bytes > V4_ANEL_BYTES) return G3D_NAO;
    if (!v4b[V4S_ANEL].pag) {
        if (v4_ocioso() != G3D_OK) return G3D_FALHA;
        if (!v4_alocar(V4S_ANEL, V4_ANEL_BYTES)) return G3D_NAO;
        v4_anel_pos = 0;
    }
    if (v4_anel_pos + bytes > V4_ANEL_BYTES) {
        if (v4_ocioso() != G3D_OK) return G3D_FALHA;
        v4_anel_pos = 0;
        v4_n_voltas++;
    }
    *gfx = v4_gfx(V4S_ANEL) + v4_anel_pos;
    *cpu = v4_cpu(V4S_ANEL) + v4_anel_pos;
    v4_anel_pos += bytes;
    return G3D_OK;
}

/* Pone el destino del lote (otro destino: otro lote). */
static void v4_destino(uint32_t cor, uint32_t ze)
{
    v4_dcor = cor; v4_dze = ze;
    quero_dest4 = 0x80000000u | cor << 12 | ze;
}

static int v4_tex(const gpu3d_v4_amostra_t *a, bool cubo, i9_tex4_t *t)
{
    if (!a->rec || a->rec >= G3D4_RECURSOS) return G3D_NAO;
    const v4r_t *x = &v4r[a->rec];
    if (!x->usado || x->tipo == G3D4_R_ZE || (x->tipo == G3D4_R_CUBO) != cubo) return G3D_NAO;
    memset(t, 0, sizeof *t);
    t->dir = v4_gfx((int)a->rec); t->passo = x->passo; t->larg = x->larg; t->alt = x->alt;
    t->niveis = x->niveis; t->cubo = cubo; t->qpitch = x->qpitch;
    t->min_img = (uint8_t)a->min_img; t->min_mip = (uint8_t)a->min_mip; t->mag_img = (uint8_t)a->mag_img;
    t->wrap_s = (uint8_t)a->wrap_s; t->wrap_t = (uint8_t)a->wrap_t;
    return G3D_OK;
}

static int v4_desenhar_i(const gpu3d_v4_des_t *du)
{
    static gpu3d_v4_des_t D;
    D = *du;                                     /* copia: el programa no puede cambiarla a mitad */
    const gpu3d_v4_des_t *d = &D;
    if (d->programa >= G3D4_PROGRAMAS || !v4p[d->programa].usado || !d->alvo_cor || d->alvo_cor >= G3D4_RECURSOS ||
        d->alvo_ze >= G3D4_RECURSOS || d->modo < G3D4_PRIM_TRIANGULOS || d->modo > G3D4_PRIM_LEQUE || !d->n || !d->nverts) return G3D_NAO;
    const v4p_t *p = &v4p[d->programa];
    if (d->natrib != p->vs.natrib || d->namostras[0] != p->vs.namost || d->namostras[1] != p->fs.namost) return G3D_NAO;
    const v4r_t *c = &v4r[d->alvo_cor], *z = d->alvo_ze ? &v4r[d->alvo_ze] : NULL;
    if (!c->usado || (c->tipo != G3D4_R_ALVO && c->tipo != G3D4_R_TEX2D)) return G3D_NAO;
    if (z && (!z->usado || z->tipo != G3D4_R_ZE || z->larg != c->larg || z->alt != c->alt)) return G3D_NAO;
    const gpu3d_v4_estado_t *e = &d->e;
    if ((e->z_on && !z) || (e->est_on && (!z || !z->est))) return G3D_NAO;
    static i9_des4_t q;
    memset(&q, 0, sizeof q);
    q.vs = &p->vs; q.ps = &p->fs;
    q.k_vs = v4_gfx(V4S_PROG(d->programa)) - zona_gfx;
    q.k_ps = q.k_vs + p->off_fs;
    for (int et = 0; et < 2; et++) {
        const i4v4_cab_t *h = et ? &p->fs : &p->vs;
        for (uint32_t i = 0; i < h->namost; i++)
            if (v4_tex(&d->am[et][i], ((h->cubo >> i) & 1u) != 0, et ? &q.tf[i] : &q.tv[i]) != G3D_OK) return G3D_NAO;
    }
    /* los datos del dibujo al anillo: atributos (los constantes, repetidos), índices y constantes */
    int r;
    uint8_t *cpu;
    q.n_atr = (uint8_t)d->natrib;
    for (uint32_t k = 0; k < d->natrib; k++) {
        const gpu3d_v4_atrib_t *a = &d->at[k];
        i9_atr4_t *t = &q.at[k];
        if (a->ativo) {
            if (a->comps < 1 || a->comps > 4 || a->passo < a->comps * 4u || a->passo > 2048u || (a->passo & 3u)) return G3D_NAO;
            uint32_t span = (d->nverts - 1u) * a->passo + a->comps * 4u;
            if (!usuario_ok((const void *)(uintptr_t)a->dados, span, false)) return G3D_NAO;
            if ((r = v4_anel(span, &t->dir, &cpu)) != G3D_OK) return r;
            memcpy(cpu, (const void *)(uintptr_t)a->dados, span);
            t->bytes = span; t->passo = a->passo; t->comps = (uint8_t)a->comps;
        } else {
            uint32_t span = d->nverts * 16u;
            if ((r = v4_anel(span, &t->dir, &cpu)) != G3D_OK) return r;
            uint32_t *w = (uint32_t *)(void *)cpu;
            for (uint32_t i = 0; i < d->nverts * 4u; i++) w[i] = a->cte[i & 3u];
            t->bytes = span; t->passo = 16; t->comps = 4;
        }
    }
    if (d->tipo_ind) {
        uint32_t b = d->n * d->tipo_ind;
        if (!usuario_ok((const void *)(uintptr_t)d->indices, b, false)) return G3D_NAO;
        if ((r = v4_anel(b, &q.ib, &cpu)) != G3D_OK) return r;
        memcpy(cpu, (const void *)(uintptr_t)d->indices, b);
        q.ib_bytes = b; q.ib_tam = (uint8_t)d->tipo_ind;
    }
    for (int et = 0; et < 2; et++) {
        const i4v4_cab_t *h = et ? &p->fs : &p->vs;
        if (!h->npush) continue;
        uint32_t b = h->npush * 32u, nu = d->nunif[et] < h->npush * 2u ? d->nunif[et] : h->npush * 2u;
        if (nu && !usuario_ok((const void *)(uintptr_t)d->unif[et], nu * 16u, false)) return G3D_NAO;
        if ((r = v4_anel(b, et ? &q.cst_ps : &q.cst_vs, &cpu)) != G3D_OK) return r;
        memset(cpu, 0, b);
        if (nu) memcpy(cpu, (const void *)(uintptr_t)d->unif[et], nu * 16u);
    }
    q.topologia = (uint8_t)d->modo;              /* G3D4_PRIM_TRIANGULOS/TIRA/LEQUE = 3DPRIM_TRILIST/TRISTRIP/TRIFAN */
    q.n = d->n;
    q.mocs = (uint8_t)MOCS_RAM;
    /* el estado de fragmentos en los códigos de la GPU */
    q.mez = e->mez_on != 0;
    int fo = i4_fator((int)e->src_rgb), fd = i4_fator((int)e->dst_rgb), fao = i4_fator((int)e->src_a), fad = i4_fator((int)e->dst_a);
    if (fo < 0 || fd < 0 || fao < 0 || fad < 0 || e->eq_rgb > 2 || e->eq_a > 2) return G3D_NAO;
    q.f_orig = (uint8_t)fo; q.f_dest = (uint8_t)fd; q.f_orig_a = (uint8_t)fao; q.f_dest_a = (uint8_t)fad;
    q.eq = (uint8_t)e->eq_rgb; q.eq_a = (uint8_t)e->eq_a;
    for (int i = 0; i < 4; i++) q.cor_mez[i] = e->cor_mez[i];
    q.mascara = (uint8_t)(e->masc_cor & 15u);
    q.z_on = e->z_on != 0; q.z_escrita = e->z_escrita != 0;
    q.z_func = (uint8_t)i4_cmp((int)(e->z_func & 7u));
    if (e->est_on) {
        for (int k = 0; k < 2; k++) {
            const gpu3d_v4_est_t *s = &e->est[k];
            q.est[k] = (i9_est4_t){ 1, (uint8_t)i4_cmp((int)(s->func & 7u)), (uint8_t)s->ref, (uint8_t)s->masc_v, (uint8_t)s->masc_e,
                                    (uint8_t)i4_op_est((int)(s->falha & 7u)), (uint8_t)i4_op_est((int)(s->zfalha & 7u)),
                                    (uint8_t)i4_op_est((int)(s->zpassa & 7u)) };
        }
    }
    static const uint8_t cull[4] = { 1, 2, 3, 0 };   /* nada, frente, espaldas, todas -> CULLMODE_NONE, FRONT, BACK, BOTH */
    q.cull = cull[e->cull & 3u];
    /* Las filas del destino son la y de GL (sin dar la vuelta): una cara CCW en GL se ve CW con la y hacia abajo de la GPU */
    q.frente = e->frente_ccw ? 0 : 1;
    q.off_on = e->off_on != 0; q.off_fator = e->off_fator; q.off_unid = e->off_unid;
    if (e->tij_on) {
        int x0 = e->tij[0] < 0 ? 0 : e->tij[0], y0 = e->tij[1] < 0 ? 0 : e->tij[1];
        int x1 = e->tij[0] + e->tij[2], y1 = e->tij[1] + e->tij[3];
        if (x1 > c->larg) x1 = c->larg;
        if (y1 > c->alt) y1 = c->alt;
        q.tij_on = 1;
        if (x0 >= x1 || y0 >= y1) { q.tx0 = 1; q.ty0 = 1; q.tx1 = 0; q.ty1 = 0; }
        else { q.tx0 = (uint16_t)x0; q.ty0 = (uint16_t)y0; q.tx1 = (uint16_t)(x1 - 1); q.ty1 = (uint16_t)(y1 - 1); }
    }
    i4_vista(e->vp[0], e->vp[1], e->vp[2], e->vp[3], e->z_escala, e->z_trasl, q.vp);
    /* el lote del destino */
    v4_destino(d->alvo_cor, d->alvo_ze);
    if (!lote_abrir()) return G3D_FALHA;
    if (!i9_lote_cabe4(&lote)) {
        n_cheios++;
        if (!lote_enviar("lote lleno (v4)") || !lote_abrir()) { ligado = false; return G3D_FALHA; }
    }
    if (i9_lote_desenho4(&lote, &q) != 0) {
        snformatar(mot_ultimo, sizeof mot_ultimo, "el dibujo v4 no cabe en el lote o no cuadra (error interno)");
        klog("[GPU3D] intel9: %s\n", mot_ultimo);
        lote_aberto = false;
        return G3D_FALHA;
    }
    if (!v4_n_des++)
        klog("[GPU3D] intel9 v4: primer dibujo: %u %s, %u atributos, %u+%u texturas, destino %ux%u%s\n", d->n,
             d->tipo_ind ? "indices" : "vertices", d->natrib, d->namostras[0], d->namostras[1], c->larg, c->alt, z ? " con Z" : "");
    if (flags & FL_V4_SINC) {
        bool ok = lote_terminar(500, "dibujo v4 sincronizado");
        if (v4_n_des <= 16)
            klog("[GPU3D] intel9 v4 sinc: dibujo %u (programa %u, %u %s, modo %u): %s\n", v4_n_des, d->programa, d->n,
                 d->tipo_ind ? "indices" : "vertices", d->modo, ok ? "bien" : "CUELGA");
        if (!ok) { i9_detalle("al dibujar (v4)"); return G3D_FALHA; }
    }
    return G3D_OK;
}

static int v4_desenhar(const gpu3d_v4_des_t *du)
{
    if (!ligado) return G3D_FALHA;
    int r = v4_desenhar_i(du);
    quero_dest4 = 0;
    if (r == G3D_NAO && v4_n_nao++ < 8) klog("[GPU3D] intel9 v4: un dibujo no se hace (programa %u)\n", du->programa);
    return r;
}

/* Limpiar: un rectángulo de v1 (sin VS, el sombreador de color) en el destino v4, con el Z siempre y el esténcil REPLACE. */
static int v4_limpar(const gpu3d_v4_limpar_t *lp)
{
    if (!ligado) return G3D_FALHA;
    if (!lp->alvo_cor || lp->alvo_cor >= G3D4_RECURSOS || lp->alvo_ze >= G3D4_RECURSOS) return G3D_NAO;
    const v4r_t *c = &v4r[lp->alvo_cor], *z = lp->alvo_ze ? &v4r[lp->alvo_ze] : NULL;
    if (!c->usado || (c->tipo != G3D4_R_ALVO && c->tipo != G3D4_R_TEX2D)) return G3D_NAO;
    if (z && (!z->usado || z->tipo != G3D4_R_ZE || z->larg != c->larg || z->alt != c->alt)) return G3D_NAO;
    bool mc = (lp->mascara & 1u) != 0, mz = (lp->mascara & 2u) && z, me = (lp->mascara & 4u) && z && z->est;
    if (!mc && !mz && !me) return G3D_OK;
    uint64_t t0 = prazo_tsc();
    i9_desenho_t d;
    memset(&d, 0, sizeof d);
    d.formato = I9_FMT_V1; d.k_ps = Z_K_COR;
    d.mascara = mc ? 15 : 0;
    d.f_orig = 1; d.f_dest = 0x11;
    d.z_teste = d.z_escrita = mz; d.func_z = 0;                       /* ALWAYS */
    if (me) {
        d.est = true; d.est_func = 0; d.est_ref = (uint8_t)lp->est; d.est_mascara = 0xFF; d.est_escrita = 0xFF;
        d.est_falha = d.est_zfalha = d.est_zpassa = 2;                /* REPLACE */
    }
    uint32_t cor = i4_unorm8(lp->cor[3]) << 24 | i4_unorm8(lp->cor[0]) << 16 | i4_unorm8(lp->cor[1]) << 8 | i4_unorm8(lp->cor[2]);
    uint32_t zf = i4_f_de_double(lp->z_lo, lp->z_hi), um = 0x3F800000u;
    uint32_t x1 = g3d_float_de_fixo(c->larg, 0), y1 = g3d_float_de_fixo(c->alt, 0);
    gpu3d_vert_t v[6];
    v[0] = (gpu3d_vert_t){ 0, 0, zf, um, cor, 0, 0, 0 };
    v[1] = (gpu3d_vert_t){ x1, 0, zf, um, cor, 0, 0, 0 };
    v[2] = (gpu3d_vert_t){ 0, y1, zf, um, cor, 0, 0, 0 };
    v[3] = v[2]; v[4] = v[1];
    v[5] = (gpu3d_vert_t){ x1, y1, zf, um, cor, 0, 0, 0 };
    v4_destino(lp->alvo_cor, lp->alvo_ze);
    int r = desenho_d(&d, v, 6, I9_VERT_BYTES, NULL, t0);
    quero_dest4 = 0;
    if (r == G3D_OK) v4_n_lim++;
    return r;
}

static void v4_soltar_tudo(void)
{
    bool algo = false;
    for (int s = 0; s < V4_SLOTS && !algo; s++) algo = v4b[s].pag != 0;
    if (!algo) return;
    if (ligado && v4_ocioso() != G3D_OK) klog("[GPU3D] intel9 v4: la GPU no termino al soltar lo de v4\n");
    if (v4_n_des || v4_n_lim)
        klog("[GPU3D] intel9 v4 (D518): %u dibujos, %u limpiezas, %u subidas, %u lecturas, %u programas (%u rechazados), %u vueltas del "
             "anillo, %u dibujos no hechos\n", v4_n_des, v4_n_lim, v4_n_sub, v4_n_ler, v4_n_prog, v4_n_rech, v4_n_voltas, v4_n_nao);
    v4_soltar_memoria();
    v4_n_des = v4_n_lim = v4_n_sub = v4_n_ler = v4_n_prog = v4_n_rech = v4_n_voltas = v4_n_nao = 0;
    (void)v4_mot;
}

static const gpu3d_v4_driver_t i9_v4 = {
    .caps = v4_caps,
    .programa = v4_programa,
    .recurso = v4_recurso,
    .subir = v4_subir,
    .desenhar = v4_desenhar,
    .limpar = v4_limpar,
    .ler = v4_ler,
    .soltar_tudo = v4_soltar_tudo,
};
