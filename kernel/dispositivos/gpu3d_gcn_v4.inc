// SPDX-License-Identifier: GPL-2.0-or-later
/* gpu3d_gcn_v4.inc - gpu3d v4 (D642) en la APU Carrizo (1002:9874): los sombreadores de SaguiGL 2.0 (OpenGL ES 2.0) por
 * la GPU.
 *
 * Se incluye al final de gpu3d_gcn.c (usa su lote, sus vallas y su memoria). La libsgl traduce la RI de cada programa a
 * la ISA de GCN 3 (userland/libsgl/sgl_gcn.c, formato kernel/inc/gcn_v4.h); aquí se comprueba entero sobre una copia del
 * kernel (g4v4_validar, en gcn_v4.c) y se copia a la memoria del 3D.
 *
 * Memoria: dos zonas propias tomadas de las arenas del driver al primer uso y devueltas al cerrar (la arena solo tiene 48
 * bloques y aquí hay hasta 512 recursos y 64 programas): la «legible» (de la parte que la CPU ve por la RAM con caché:
 * los destinos de color, para leerlos deprisa) y la general (texturas, Z, programas y el anillo de 4 MB con los vértices,
 * índices, uniformes y tablas de texturas de cada dibujo). Antes de soltar, reutilizar o escribir algo que la GPU pueda
 * estar leyendo se espera a la valla (terminar: con plazo y cediendo la CPU, nunca dormida: D637); el anillo vuelve a
 * empezar en cada espera.
 *
 * Cada dibujo pone todo su estado (g4v4_desenho); el destino (color y Z) solo cuando cambia, tras esperar a lo dibujado en
 * el anterior. Limpiar es el rectángulo de v1 en el destino v4. Al volver a v1-v3, g4v4_sair repone lo que v4 tocó.
 * Texturas 2D con niveles (solo potencias de 2), sin cubos ni esténcil: lo demás contesta G3D_NAO y la libsgl lo dibuja
 * por la CPU. La GPU solo lee de las zonas (los V# llevan su tamaño en NUM_RECORDS) y solo escribe en el destino (los
 * cuatro recortes al tamaño del recurso).
 *
 * Se anuncia de serie (v4_confirmada: Carrizo confirmada en el 745 G3); «inicio 28ffc 40» lo pedía antes y sigue valiendo;
 * «80» lo quita; «20» espera y anota los 16 primeros dibujos con los contadores de la tubería; los bits 0x100 a 0x4000
 * apagan piezas del traductor (G4V4_SEM_* << 8); los bits 0x10000 a 0x100000 eligen otra disposición de los niveles de
 * las texturas (G4V4_VAR_* << 16), para dar con la del hardware sin recompilar. Aun anunciado, la libsgl hace su autoprueba contra la CPU; si una valla
 * no llega, el anillo se para y el 3D se apaga, como siempre. */

#define V4_ANEL_BYTES  (4u << 20)
#define V4_PAD         64u
#define V4_SLOTS       (G3D4_RECURSOS + G3D4_PROGRAMAS + 1)
#define V4S_PROG(i)    (G3D4_RECURSOS + (int)(i))
#define V4S_ANEL       (G3D4_RECURSOS + G3D4_PROGRAMAS)
#define V4_ZONA_MIN    (2u << 20)

typedef struct { uint8_t zona; uint32_t off, bytes; } v4bloco_t;         /* zona 0: libre; 1 legible; 2 general */
typedef struct {
    uint8_t  usado, tipo, zbits, mip_ok, niv_ped;
    uint16_t larg, alt;
    uint32_t alvo_ger;               /* la «generación» (v4_ger) en la que se dibujó en él por última vez */
    g4v4_disp_t d;
} v4r_t;
typedef struct { bool usado; g4v4_cab_t vs, ps; uint32_t off_ps; } v4p_t;

static v4bloco_t v4b[V4_SLOTS];
static g3d_buffer_t v4z[3];          /* [1] la zona legible (arena_v), [2] la general (arena_g) */
static v4r_t     v4r[G3D4_RECURSOS];
static v4p_t     v4p[G3D4_PROGRAMAS];
/* v4_dcor, v4_dze: en gpu3d_gcn.c (gcn_alvo los pone a 0) */
static bool      v4_anunciado;
static uint32_t  v4_n_des, v4_n_lim, v4_n_sub, v4_n_ler, v4_n_prog, v4_n_rech, v4_n_voltas, v4_n_nao, v4_n_mud, v4_n_esp_tex, v4_n_mov, v4_sinc;
static uint8_t   v4_cv[G3D4_TGSI_MAX], v4_cf[G3D4_TGSI_MAX];
static const char *v4_porque = "";

/* Las máquinas en las que la autoprueba v4 de la libsgl ya salió bien (D642, addenda): ahí se anuncia de serie. El 3D de
 * GCN solo arranca en Carrizo 1002:9874 (gcn_alvo), confirmada en el HP 745 G3 (D642, revisión): de serie. La autoprueba por
 * escenas de la libsgl sigue decidiendo (lo que no cuadre va por la CPU) y «inicio 28ffc 80» lo quita. */
static bool v4_confirmada(void) { return true; }

static uint64_t v4_mc(int s) { return v4z[v4b[s].zona].gpu + v4b[s].off; }
static volatile uint8_t *v4_cpu(int s) { return (volatile uint8_t *)v4z[v4b[s].zona].cpu + v4b[s].off; }
static void v4_soltar_bloco(int s) { v4b[s] = (v4bloco_t){ 0, 0, 0 }; }

/* Las dos zonas, de lo que quede en las arenas (la mayor que quepa, a mitades). */
static bool v4_zonas(void)
{
    if (v4z[2].usado) return true;
    for (int z = 1; z <= 2; z++) {
        g3d_arena_t *a = z == 1 ? &arena_v : &arena_g;
        uint64_t livre = g3d_arena_livre(a);
        uint32_t t = livre > (64u << 20) ? (64u << 20) : (uint32_t)livre & ~0xFFFFFu;
        for (; t >= V4_ZONA_MIN; t -= t > (8u << 20) ? (4u << 20) : (1u << 20))
            if (g3d_buffer_criar(a, &v4z[z], G3D_BUF_TEXTURA, t, 4096)) break;
        if (t < V4_ZONA_MIN) v4z[z] = (g3d_buffer_t){ 0 };
    }
    if (!v4z[2].usado) { if (v4z[1].usado) soltar(&v4z[1]); v4z[1] = (g3d_buffer_t){ 0 }; return false; }
    klog("[GPU3D] gcn v4 (D642): zonas de memoria: legible %u KB en el MC %x:%x, general %u KB en %x:%x\n", (uint32_t)(v4z[1].bytes >> 10),
         (uint32_t)(v4z[1].gpu >> 32), (uint32_t)v4z[1].gpu, (uint32_t)(v4z[2].bytes >> 10), (uint32_t)(v4z[2].gpu >> 32), (uint32_t)v4z[2].gpu);
    return true;
}

/* El primer hueco de la zona en el que cabe (alineado a 256 bytes: las direcciones de los destinos, las texturas y los
 * sombreadores van en unidades de 256). La GPU no puede estar usando lo que hubiera en ese hueco: quien suelta espera. */
static bool v4_alocar_em(int s, uint8_t zona, uint32_t bytes)
{
    if (!v4z[zona].usado || !bytes) return false;
    bytes = (bytes + 255u) & ~255u;
    uint32_t ini = 0, total = (uint32_t)v4z[zona].bytes;
    for (;;) {
        if (bytes > total || ini > total - bytes) return false;
        int col = -1;
        for (int k = 0; k < V4_SLOTS && col < 0; k++)
            if (v4b[k].zona == zona && v4b[k].off < ini + bytes && ini < v4b[k].off + v4b[k].bytes) col = k;
        if (col < 0) break;
        ini = v4b[col].off + v4b[col].bytes;
    }
    v4b[s] = (v4bloco_t){ zona, ini, bytes };
    return true;
}
static bool v4_alocar(int s, uint32_t bytes, bool legivel)
{
    if (!v4_zonas()) return false;
    return legivel ? v4_alocar_em(s, 1, bytes) || v4_alocar_em(s, 2, bytes) : v4_alocar_em(s, 2, bytes) || v4_alocar_em(s, 1, bytes);
}

static void v4_zerar(void)
{
    memset(v4b, 0, sizeof v4b); memset(v4r, 0, sizeof v4r); memset(v4p, 0, sizeof v4p);
    v4z[1] = v4z[2] = (g3d_buffer_t){ 0 };
    v4_dcor = v4_dze = 0;
    v4_pos = 0;
    estado_v4 = false;
}

static void v4_detalle(const char *fase)
{
    uint32_t usados[3] = { 0, 0, 0 }, nr = 0, np = 0;
    for (int s = 0; s < V4_SLOTS; s++) usados[v4b[s].zona] += v4b[s].bytes;
    for (int i = 0; i < G3D4_RECURSOS; i++) nr += v4r[i].usado;
    for (int i = 0; i < G3D4_PROGRAMAS; i++) np += v4p[i].usado;
    klog("[GPU3D] gcn: 3d, %s: v4 (D642): %s; %u dibujos, %u limpiezas, %u subidas, %u lecturas, %u programas (%u rechazados), %u cambios de destino, "
         "%u esperas por texturas recien dibujadas, %u vueltas del anillo, %u destinos movidos a la zona legible, %u dibujos no hechos (%s); "
         "%u recursos y %u programas vivos; zona legible %u de %u KB, general %u de %u KB\n", fase,
         v4_anunciado ? "preguntado" : "sin preguntar", v4_n_des, v4_n_lim, v4_n_sub, v4_n_ler, v4_n_prog, v4_n_rech, v4_n_mud, v4_n_esp_tex, v4_n_voltas,
         v4_n_mov, v4_n_nao, v4_porque, nr, np, usados[1] >> 10, (uint32_t)(v4z[1].bytes >> 10), usados[2] >> 10, (uint32_t)(v4z[2].bytes >> 10));
}

static int v4_nao(const char *por)
{
    v4_porque = por;
    if (v4_n_nao++ < 12u) klog("[GPU3D] gcn v4: no se hace por la GPU: %s\n", por);
    return G3D_NAO;
}

static int v4_caps(gpu3d_v4_caps_t *c)
{
    if (!ligado) return G3D_FALHA;
    bool pedido = (dep & DEP_COM_V4) || v4_confirmada();
    bool sim = pedido && !(dep & DEP_SEM_V4) && cena_bem;
    if (!v4_anunciado) {
        v4_anunciado = true;
        if (sim) klog("[GPU3D] gcn v4 (D642): anunciado (la libsgl hara su autoprueba contra la CPU); piezas apagadas por gpu3d-gcn.conf: %x\n",
                      (dep >> 8) & 0x7Fu);
        if (sim && (dep >> 16)) klog("[GPU3D] gcn v4: variante de la disposicion de los niveles: %x\n", (dep >> 16) & 0x1Fu);
        if (!sim) klog("[GPU3D] gcn v4 (D642): sin anunciar (%s)\n", !cena_bem ? "la escena del arranque no salio" : (dep & DEP_SEM_V4) ? "lo quita gpu3d-gcn.conf" :
                  "\"inicio 28ffc 40\" en /sistema/conf/gpu3d-gcn.conf lo pide");
    }
    if (!sim) return G3D_NAO;
    c->bits = 0;                         /* sin esténcil y sin cubos: la libsgl los dibuja por la CPU */
    c->max_lado = MAX_ALVO;
    c->max_bytes = G3D4_BYTES_MAX;
    c->formato = G3D4_FMT_GCN;
    c->formato_info = (dep >> 8) & 0x7Fu;
    return G3D_OK;
}

/* ------------------------------------------------------------------ programas */
static int v4_programa(unsigned id, const char *vs, unsigned nvs, const char *fs, unsigned nfs)
{
    if (!ligado) return G3D_FALHA;
    if (id >= G3D4_PROGRAMAS) return G3D_NAO;
    if (v4p[id].usado || v4b[V4S_PROG(id)].zona) {
        if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;      /* un dibujo mandado puede estar ejecutándolo */
        v4_soltar_bloco(V4S_PROG(id));
        memset(&v4p[id], 0, sizeof v4p[id]);
    }
    if (!vs) return G3D_OK;
    if (nvs > sizeof v4_cv || nfs > sizeof v4_cf || nvs < sizeof(g4v4_cab_t) || nfs < sizeof(g4v4_cab_t)) return G3D_NAO;
    /* copia a la memoria del kernel antes de comprobar (otro hilo del programa podría cambiarla después) */
    memcpy(v4_cv, vs, nvs); memcpy(v4_cf, fs, nfs);
    char m[96];
    bool ok = g4v4_validar(v4_cv, nvs, 0, m, sizeof m) != 0;
    if (ok) ok = g4v4_validar(v4_cf, nfs, 1, m, sizeof m) != 0;
    if (!ok) {
        if (v4_n_rech++ < 8u) klog("[GPU3D] gcn v4: programa %u rechazado al comprobarlo: %s\n", id, m);
        return G3D_NAO;
    }
    v4p_t *p = &v4p[id];
    memcpy(&p->vs, v4_cv, sizeof p->vs);
    memcpy(&p->ps, v4_cf, sizeof p->ps);
    uint32_t bv = p->vs.ndw * 4u, bp = p->ps.ndw * 4u;
    p->off_ps = (bv + V4_PAD + 255u) & ~255u;
    if (!v4_alocar(V4S_PROG(id), p->off_ps + bp + V4_PAD, false)) { memset(p, 0, sizeof *p); return v4_nao("sin memoria para un programa"); }
    /* El trozo es nuevo o lo soltó alguien que ya esperó a la GPU: se escribe sin esperar; la caché de instrucciones de
     * las CU se invalida antes del primer dibujo que lo use (D638: sh_sujo). */
    volatile uint8_t *d = v4_cpu(V4S_PROG(id));
    for (uint32_t k = 0; k < (p->off_ps + bp + V4_PAD) / 4u; k++) ((volatile uint32_t *)d)[k] = 0;
    escrever(d, v4_cv + sizeof p->vs, bv);
    escrever(d + p->off_ps, v4_cf + sizeof p->ps, bp);
    gcn_gfx_3d_escrito();
    sh_sujo = true;
    p->usado = true;
    if (!v4_n_prog++)
        klog("[GPU3D] gcn v4: primer programa: vertices %u palabras (%u VGPR, %u atributos, %u uniformes, %u parametros), fragmentos %u palabras "
             "(%u VGPR, %u uniformes, entradas %x, %u texturas, banderas %x) en el MC %x:%x\n", p->vs.ndw, p->vs.nvgpr, p->vs.natrib, p->vs.nuni,
             p->vs.nparam, p->ps.ndw, p->ps.nvgpr, p->ps.nuni, p->ps.ent_masc, p->ps.namost, p->ps.flags, (uint32_t)(v4_mc(V4S_PROG(id)) >> 32),
             (uint32_t)v4_mc(V4S_PROG(id)));
    return G3D_OK;
}

/* ------------------------------------------------------------------ recursos */
static bool v4_pot2(uint32_t v) { return v && !(v & (v - 1u)); }
static bool v4_cor(const v4r_t *x) { return x->usado && (x->tipo == G3D4_R_ALVO || x->tipo == G3D4_R_TEX2D) && v4b[x - v4r].zona; }

static int v4_recurso(const gpu3d_v4_rec_t *g)
{
    if (!ligado) return G3D_FALHA;
    v4r_t *x = &v4r[g->id];
    if (x->usado) {
        if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
        v4_soltar_bloco((int)g->id);
        memset(x, 0, sizeof *x);
        if (v4_dcor == g->id || v4_dze == g->id) { v4_dcor = v4_dze = 0; tem_alvo = false; }
    }
    if (!g->larg) return G3D_OK;
    if (g->larg > MAX_ALVO || g->alt > MAX_ALVO) return v4_nao("recurso demasiado grande");
    v4r_t n;
    memset(&n, 0, sizeof n);
    n.usado = 1; n.tipo = (uint8_t)g->tipo; n.larg = (uint16_t)g->larg; n.alt = (uint16_t)g->alt; n.niv_ped = (uint8_t)g->niveis;
    if (g->tipo == G3D4_R_CUBO) { *x = n; return G3D_OK; }      /* existe (la libsgl crea uno negro), pero no se muestrea: los cubos van por la CPU */
    if (g->tipo == G3D4_R_ZE) {
        if (g->estencil) return G3D_NAO;                         /* sin esténcil (no se anuncia G3D4_C_ESTENCIL) */
        n.zbits = g->zbits == 16u ? 16 : 24;
        if (!g4v4_disposicao(g->larg, g->alt, 1, &n.d)) return G3D_NAO;
        if (!v4_alocar((int)g->id, n.d.passo_px[0] * n.d.filas[0] * (n.zbits == 16 ? 2u : 4u), false)) return v4_nao("sin memoria para un Z");
    } else {
        /* niveles: solo con lados potencia de 2 y de 32 o más (la disposición de los demás no está comprobada, y de los
         * niveles de menos de 4 píxeles tampoco: una textura pequeña se quedaría sin casi ninguno): si no, solo el 0 */
        n.mip_ok = g->niveis > 1u && v4_pot2(g->larg) && v4_pot2(g->alt) && g->larg >= 32u && g->alt >= 32u;
        if (!g4v4_disposicao_v(g->larg, g->alt, n.mip_ok ? g->niveis : 1u, (dep >> 16) & 0x1Fu, &n.d)) return G3D_NAO;
        if (!v4_alocar((int)g->id, n.d.bytes, false)) return v4_nao("sin memoria para una textura o un destino");
    }
    *x = n;
    return G3D_OK;
}

/* ¿Está el bloque en la parte que la CPU lee por la RAM con caché? */
static bool v4_legivel(int s) { return v4b[s].zona == 1 && v4z[1].gpu - mem.mc + v4b[s].off + v4b[s].bytes <= mem.lei_bytes; }

/* La vista para leer un bloque: por la RAM con caché si se puede (sin líneas viejas), si no por el BAR 0. */
static const volatile uint32_t *v4_vista_ler(int s, uint32_t bytes)
{
    if (v4_legivel(s)) {
        g3d_buffer_t t = { true, G3D_BUF_ALVO, v4_mc(s), bytes, NULL, 0, 0, 0, 0 };
        const volatile uint32_t *p = vista_lei(&t, bytes);
        if (p) return p;
    }
    gcn_gfx_3d_invalidar();
    return (const volatile uint32_t *)v4_cpu(s);
}

static int v4_subir(const gpu3d_v4_subir_t *s)
{
    if (!ligado) return G3D_FALHA;
    v4r_t *x = &v4r[s->id];
    if (!x->usado || x->tipo == G3D4_R_ZE) return G3D_NAO;
    if (x->tipo == G3D4_R_CUBO) return G3D_OK;
    if (s->face) return G3D_NAO;
    if (s->nivel >= x->d.niveis) return G3D_OK;                 /* niveles que no se guardan (ver v4_recurso) */
    uint32_t l = (uint32_t)x->larg >> s->nivel, a = (uint32_t)x->alt >> s->nivel;
    if (!l) l = 1;
    if (!a) a = 1;
    if (s->x > l || s->larg > l - s->x || s->y > a || s->alt > a - s->y) return G3D_NAO;
    if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;   /* que la GPU no la esté leyendo (ni dibujando en ella) */
    volatile uint8_t *base = v4_cpu((int)s->id) + x->d.off[s->nivel];
    const uint8_t *src = (const uint8_t *)(uintptr_t)s->dados;
    int32_t ps = (int32_t)s->passo;
    if (s->invertir) { src += (s->alt - 1u) * s->passo; ps = -ps; }
    for (uint32_t j = 0; j < s->alt; j++)
        escrever(base + ((s->y + j) * x->d.passo_px[s->nivel] + s->x) * 4u, src + (int32_t)j * ps, s->larg * 4u);
    gcn_gfx_3d_escrito();
    v4_n_sub++;
    return G3D_OK;
}

static int v4_ler(const gpu3d_v4_ler_t *l)
{
    if (!ligado) return G3D_FALHA;
    v4r_t *x = &v4r[l->rec];
    if (!v4_cor(x)) return G3D_NAO;
    if (l->x > x->larg || l->larg > (uint32_t)x->larg - l->x || l->y > x->alt || l->alt > (uint32_t)x->alt - l->y) return G3D_NAO;
    uint64_t t0 = prazo_tsc();
    if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
    const volatile uint32_t *o = v4_vista_ler((int)l->rec, x->d.passo_px[0] * x->d.filas[0] * 4u);
    uint8_t *dest = (uint8_t *)(uintptr_t)l->dest;
    for (uint32_t j = 0; j < l->alt; j++) {
        uint32_t *d = (uint32_t *)(void *)(dest + (int32_t)j * l->passo);
        const volatile uint32_t *f = o + (l->y + j) * x->d.passo_px[0] + l->x;
        for (uint32_t i = 0; i < l->larg; i++) d[i] = f[i];
    }
    v4_n_ler++; n_ler++; ct.ler++; ct.us_ler += us_de(t0);
    return G3D_OK;
}

/* ------------------------------------------------------------------ el destino */

/* Un destino de color que no está en la zona legible se lleva a ella (si cabe), para leerlo por la RAM con caché. La
 * GPU ya terminó con él (lo llama v4_destino tras esperar). */
static void v4_mover_legivel(uint32_t id)
{
    v4r_t *x = &v4r[id];
    if (v4_legivel((int)id) || !v4z[1].usado) return;
    v4bloco_t velho = v4b[id];
    v4b[id].zona = 0;
    if (!v4_alocar_em((int)id, 1, velho.bytes) || !v4_legivel((int)id)) { v4b[id] = velho; return; }
    gcn_gfx_3d_invalidar();
    const volatile uint32_t *o = (const volatile uint32_t *)((volatile uint8_t *)v4z[velho.zona].cpu + velho.off);
    volatile uint32_t *d = (volatile uint32_t *)v4_cpu((int)id);
    for (uint32_t k = 0; k < x->d.bytes / 4u; k++) d[k] = o[k];
    gcn_gfx_3d_escrito();
    v4_n_mov++;
}

static int v4_destino(uint32_t cor, uint32_t ze)
{
    v4r_t *c = &v4r[cor], *z = ze ? &v4r[ze] : NULL;
    if (tem_alvo && v4_dcor == cor && v4_dze == ze) { c->alvo_ger = v4_ger; return G3D_OK; }
    /* lo dibujado en el destino anterior, a la memoria (y nada pendiente que use el Z o el color que se van) */
    if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
    v4_mover_legivel(cor);
    alvo = (gcn3d_alvo_t){ v4_mc((int)cor), c->d.passo_px[0], c->larg, c->alt, c->d.filas[0], z ? v4_mc((int)ze) : 0, z ? z->zbits : 0u, false };
    if (!garantir(GCN3D_ALVO_DW)) return falhou("el anillo no admite la entrega");
    uint32_t n0 = lt.n;
    if (!gcn3d_alvo(&lt, &alvo)) { lt.n = n0; lt.erro = false; tem_alvo = false; v4_dcor = v4_dze = 0; return v4_nao("el destino no vale para la GPU"); }
    tem_alvo = true;
    est_valido = false;
    raster3_valido = false;
    v4_dcor = cor; v4_dze = ze;
    c->alvo_ger = v4_ger;
    v4_n_mud++;
    return G3D_OK;
}

/* Los recursos de color y Z de un dibujo o una limpieza: 0 si no valen. */
static bool v4_par(uint32_t cor, uint32_t ze)
{
    if (!cor || cor >= G3D4_RECURSOS || ze >= G3D4_RECURSOS) return false;
    const v4r_t *c = &v4r[cor], *z = ze ? &v4r[ze] : NULL;
    if (!v4_cor(c)) return false;
    return !z || (z->usado && z->tipo == G3D4_R_ZE && z->larg == c->larg && z->alt == c->alt && v4b[ze].zona);
}

/* ------------------------------------------------------------------ dibujar */

static volatile uint8_t *v4_anel(uint32_t bytes, uint64_t *mc)
{
    volatile uint8_t *p = v4_cpu(V4S_ANEL) + v4_pos;
    *mc = v4_mc(V4S_ANEL) + v4_pos;
    v4_pos += (bytes + 63u) & ~63u;
    return p;
}

static int v4_desenhar_i(const gpu3d_v4_des_t *du)
{
    static gpu3d_v4_des_t D;
    D = *du;                                     /* copia: el programa no puede cambiarla a mitad */
    const gpu3d_v4_des_t *d = &D;
    if (d->programa >= G3D4_PROGRAMAS || !v4p[d->programa].usado) return v4_nao("programa que no existe");
    if (d->modo < G3D4_PRIM_TRIANGULOS || d->modo > G3D4_PRIM_LEQUE || d->n < 3u || !d->nverts) return v4_nao("primitiva que no es de triangulos");
    if (!v4_par(d->alvo_cor, d->alvo_ze)) return v4_nao("destino que no vale");
    const v4p_t *p = &v4p[d->programa];
    if (d->natrib != p->vs.natrib || d->namostras[0] != p->vs.namost || d->namostras[1] != p->ps.namost) return v4_nao("el dibujo no cuadra con su programa");
    const v4r_t *c = &v4r[d->alvo_cor], *z = d->alvo_ze ? &v4r[d->alvo_ze] : NULL;
    const gpu3d_v4_estado_t *e = &d->e;
    if (e->est_on) return v4_nao("estencil");
    if (e->z_on && !z) return v4_nao("Z sin recurso de Z");
    if (d->modo == G3D4_PRIM_TRIANGULOS && d->n % 3u) return v4_nao("triangulos sueltos con vertices de mas");
    static g4v4_des_t q;
    memset(&q, 0, sizeof q);
    q.vs = &p->vs; q.ps = &p->ps;
    /* las texturas: descriptores, y si alguna se dibujó desde la última espera, que la GPU termine antes de leerla */
    static uint32_t tab[2][G4V4_MAX_AMOST][12];
    bool esperar_tex = false;
    for (int et = 0; et < 2; et++) {
        const g4v4_cab_t *h = et ? &p->ps : &p->vs;
        for (uint32_t i = 0; i < h->namost; i++) {
            const gpu3d_v4_amostra_t *a = &d->am[et][i];
            if (!a->rec || a->rec >= G3D4_RECURSOS || !v4_cor(&v4r[a->rec])) return v4_nao("textura que no esta en la GPU (o es un cubo)");
            const v4r_t *t = &v4r[a->rec];
            bool mip = a->min_mip != 0u && t->d.niveis > 1u;
            /* pide niveles, el recurso se creó con ellos y aquí no se guardaron (no es potencia de 2): la CPU */
            if (a->min_mip && t->niv_ped > 1u && !t->mip_ok) return v4_nao("textura con niveles que no es potencia de 2 o es de menos de 32 de lado");
            if (a->rec == d->alvo_cor) return v4_nao("la textura es el destino del dibujo");
            if (t->alvo_ger == v4_ger) esperar_tex = true;
            g4v4_tdesc(tab[et][i], v4_mc((int)a->rec), t->larg, t->alt, t->d.passo_px[0], mip ? t->d.niveis : 1u, t->mip_ok && !((dep >> 16) & G4V4_VAR_SEM_POW2));
            g4v4_sdesc(tab[et][i] + 8, a->wrap_s, a->wrap_t, a->mag_img != 0u, a->min_img != 0u, mip ? a->min_mip : 0u, t->d.niveis);
        }
    }
    if (esperar_tex) { v4_n_esp_tex++; if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA; }
    int r = v4_destino(d->alvo_cor, d->alvo_ze);
    if (r != G3D_OK) return r;
    /* lo que va al anillo: vértices intercalados (float4 por atributo), índices, uniformes y tablas de texturas */
    uint32_t nu[2], bytes_v = d->nverts * 16u * d->natrib, bytes_i = d->tipo_ind ? d->n * d->tipo_ind : 0u, total;
    if (d->natrib && d->nverts > (V4_ANEL_BYTES / 2u) / (16u * d->natrib)) return v4_nao("demasiados vertices para el anillo");
    for (int et = 0; et < 2; et++) { const g4v4_cab_t *h = et ? &p->ps : &p->vs; nu[et] = d->nunif[et] < h->nuni ? d->nunif[et] : h->nuni; }
    total = ((bytes_v + 63u) & ~63u) + ((bytes_i + 63u) & ~63u) + ((nu[0] * 16u + 63u) & ~63u) + ((nu[1] * 16u + 63u) & ~63u) + 2u * 256u;
    if (total > V4_ANEL_BYTES) return v4_nao("el dibujo no cabe en el anillo");
    if (!v4b[V4S_ANEL].zona && !v4_alocar(V4S_ANEL, V4_ANEL_BYTES, false)) return v4_nao("sin memoria para el anillo de los dibujos");
    if (v4_pos + total > V4_ANEL_BYTES) {
        v4_n_voltas++;
        if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;     /* v4_pos vuelve a 0; el destino sigue puesto */
        v4r[d->alvo_cor].alvo_ger = v4_ger;
    }
    if (bytes_v) {
        for (uint32_t k = 0; k < d->natrib; k++) {
            const gpu3d_v4_atrib_t *a = &d->at[k];
            if (!a->ativo) continue;
            if (a->comps < 1u || a->comps > 4u || a->passo < a->comps * 4u || a->passo > 4096u || (a->passo & 3u) || (a->dados & 3u) ||
                !usuario_ok((const void *)(uintptr_t)a->dados, (d->nverts - 1u) * a->passo + a->comps * 4u, false)) return v4_nao("atributo fuera de la memoria del programa");
        }
        volatile uint32_t *w = (volatile uint32_t *)v4_anel(bytes_v, &q.vert_mc);
        q.vert_bytes = bytes_v;
        for (uint32_t v = 0; v < d->nverts; v++)
            for (uint32_t k = 0; k < d->natrib; k++) {
                const gpu3d_v4_atrib_t *a = &d->at[k];
                const uint32_t *o = a->ativo ? (const uint32_t *)(uintptr_t)(a->dados + v * a->passo) : a->cte;
                uint32_t nc = a->ativo ? a->comps : 4u;
                for (uint32_t cc = 0; cc < 4u; cc++) *w++ = cc < nc ? o[cc] : cc == 3u ? 0x3F800000u : 0u;
            }
    }
    if (bytes_i) {
        if ((d->indices & 3u) || !usuario_ok((const void *)(uintptr_t)d->indices, bytes_i, false)) return v4_nao("indices fuera de la memoria del programa");
        volatile uint8_t *w = v4_anel(bytes_i, &q.idx_mc);
        escrever_b(w, (const uint8_t *)(uintptr_t)d->indices, bytes_i);
        q.idx32 = d->tipo_ind == 4u;
    }
    for (int et = 0; et < 2; et++) {
        const g4v4_cab_t *h = et ? &p->ps : &p->vs;
        if (nu[et]) {
            if (!usuario_ok((const void *)(uintptr_t)d->unif[et], nu[et] * 16u, false)) return v4_nao("uniformes fuera de la memoria del programa");
            escrever(v4_anel(nu[et] * 16u, &q.uni_mc[et]), (const void *)(uintptr_t)d->unif[et], nu[et] * 16u);
            q.uni_bytes[et] = nu[et] * 16u;
        }
        if (h->flags & G4V4_F_TAB) escrever(v4_anel(h->namost * G4V4_TAB_BYTES, &q.tab_mc[et]), tab[et], h->namost * G4V4_TAB_BYTES);
        else if (et && h->namost) { memcpy(q.tex, tab[1][0], sizeof q.tex); memcpy(q.amo, tab[1][0] + 8, sizeof q.amo); }
    }
    gcn_gfx_3d_escrito();
    q.vs_mc = v4_mc(V4S_PROG(d->programa)); q.ps_mc = q.vs_mc + p->off_ps;
    q.modo = d->modo == G3D4_PRIM_TRIANGULOS ? 0 : d->modo == G3D4_PRIM_TIRA ? 1 : 2;
    q.n = d->n;
    q.z_on = e->z_on != 0u; q.z_escrita = e->z_escrita != 0u; q.z_func = (uint8_t)(e->z_func & 7u);
    q.mez = e->mez_on != 0u;
    if (e->src_rgb > 14u || e->dst_rgb > 14u || e->src_a > 14u || e->dst_a > 14u || e->eq_rgb > 2u || e->eq_a > 2u) return v4_nao("mezcla que no vale");
    q.src_rgb = (uint8_t)e->src_rgb; q.dst_rgb = (uint8_t)e->dst_rgb; q.src_a = (uint8_t)e->src_a; q.dst_a = (uint8_t)e->dst_a;
    q.eq_rgb = (uint8_t)e->eq_rgb; q.eq_a = (uint8_t)e->eq_a;
    for (int i = 0; i < 4; i++) q.cor_mez[i] = e->cor_mez[i];
    q.mascara = (uint8_t)(e->masc_cor & 15u);
    q.cull = (uint8_t)(e->cull & 3u);
    q.frente_ccw = e->frente_ccw != 0u;
    q.off_on = e->off_on != 0u; q.off_fator = e->off_fator; q.off_unid = e->off_unid; q.zbits = z ? z->zbits : 24;
    int x0 = 0, y0 = 0, x1 = c->larg, y1 = c->alt;
    if (e->tij_on) {
        /* en 64 bits: x + ancho no puede dar la vuelta */
        int64_t fx = (int64_t)e->tij[0] + e->tij[2], fy = (int64_t)e->tij[1] + e->tij[3];
        x0 = e->tij[0] < 0 ? 0 : e->tij[0] > c->larg ? c->larg : e->tij[0]; y0 = e->tij[1] < 0 ? 0 : e->tij[1] > c->alt ? c->alt : e->tij[1];
        x1 = fx < x0 ? x0 : fx > c->larg ? c->larg : (int)fx; y1 = fy < y0 ? y0 : fy > c->alt ? c->alt : (int)fy;
    }
    q.tx0 = (uint16_t)x0; q.ty0 = (uint16_t)y0; q.tx1 = (uint16_t)x1; q.ty1 = (uint16_t)y1;
    if (e->vp[0] < -32768 || e->vp[0] > 32768 || e->vp[1] < -32768 || e->vp[1] > 32768 || e->vp[2] < 0 || e->vp[2] > 32768 || e->vp[3] < 0 || e->vp[3] > 32768)
        return v4_nao("vista fuera de rango");
    g4v4_vista(e->vp[0], e->vp[1], e->vp[2], e->vp[3], e->z_escala, e->z_trasl, q.vp);
    bool sinc = (dep & DEP_V4_SINC) && v4_sinc < 16u;
    if (!garantir(G4V4_DESENHO_DW + GCN3D_INV_DW + (sinc ? 64u : 0u))) return falhou("el anillo no admite la entrega");
    if (sh_sujo) { gcn3d_invalidar_sombras(&lt); sh_sujo = false; }
    uint32_t n0 = lt.n;                           /* si el dibujo no se monta, lo anterior del lote se queda como estaba */
    if (sinc) gcn_gfx_3d_estat(&lt, false);
    if (!g4v4_desenho(&lt, &q, z != NULL)) { lt.n = n0; lt.erro = false; estado_v4 = true; est_valido = false; return v4_nao("el estado del dibujo no vale (error interno)"); }
    estado_v4 = true;
    est_valido = false;
    modo_v3 = raster3_valido = false;
    v3_pend = false;
    n_desenhos++;
    if (!v4_n_des++)
        klog("[GPU3D] gcn v4: primer dibujo: %u %s (modo %u), %u vertices de %u atributos en %x, %u+%u uniformes, %u+%u texturas, destino %ux%u (paso %u)%s, "
             "vista %x %x / %x %x, VS en %x, PS en %x\n", d->n, d->tipo_ind ? "indices" : "vertices", d->modo, d->nverts, d->natrib, (uint32_t)q.vert_mc, nu[0], nu[1],
             p->vs.namost, p->ps.namost, c->larg, c->alt, c->d.passo_px[0], z ? " con Z" : "", q.vp[0], q.vp[1], q.vp[2], q.vp[3], (uint32_t)q.vs_mc, (uint32_t)q.ps_mc);
    TRAZA("dibujo v4: programa %u, %u %s (modo %u), %u vertices, destino %u/%u\n", d->programa, d->n, d->tipo_ind ? "indices" : "vertices", d->modo, d->nverts, d->alvo_cor, d->alvo_ze);
    if (sinc) {
        uint32_t st[11];
        gcn_gfx_3d_estat(&lt, true);
        r = terminar(GPU3D_PRAZO_MS);
        if (r == G3D_OK) gcn_gfx_3d_estat_ler(st);
        klog("[GPU3D] gcn v4 sinc %u: programa %u, %u %s (modo %u): %s", v4_sinc++, d->programa, d->n, d->tipo_ind ? "indices" : "vertices", d->modo,
             r == G3D_OK ? "bien" : "LA GPU NO TERMINA\n");
        if (r != G3D_OK) return r;
        klog("; IA %u vertices y %u primitivas, VS %u, recorte entran %u y salen %u, PS %u pixeles\n", st[GCN_ESTAT_IA_VERT], st[GCN_ESTAT_IA_PRIM],
             st[GCN_ESTAT_VS], st[GCN_ESTAT_C_INV], st[GCN_ESTAT_C_PRIM], st[GCN_ESTAT_PS]);
        v4r[d->alvo_cor].alvo_ger = v4_ger;
    }
    return G3D_OK;
}

static int v4_desenhar(const gpu3d_v4_des_t *du)
{
    if (!ligado) return G3D_FALHA;
    return v4_desenhar_i(du);
}

/* Limpiar: el rectángulo de v1 (sombreadores fijos) en el destino v4, con el Z siempre. */
static int v4_limpar(const gpu3d_v4_limpar_t *lp)
{
    if (!ligado) return G3D_FALHA;
    if (!v4_par(lp->alvo_cor, lp->alvo_ze)) return v4_nao("limpieza: destino que no vale");
    bool mc = (lp->mascara & 1u) != 0, mz = (lp->mascara & 2u) && lp->alvo_ze;
    if (!mc && !mz) return G3D_OK;                 /* el esténcil no existe aquí */
    int r = v4_destino(lp->alvo_cor, lp->alvo_ze);
    if (r != G3D_OK) return r;
    uint32_t cor = g4v4_unorm8(lp->cor[3]) << 24 | g4v4_unorm8(lp->cor[0]) << 16 | g4v4_unorm8(lp->cor[1]) << 8 | g4v4_unorm8(lp->cor[2]);
    uint32_t zf = g4v4_f_de_double(lp->z_lo, lp->z_hi);
    if (zf >> 31) zf = 0;
    if (zf > 0x3F800000u) zf = 0x3F800000u;
    r = limpar_com((mc ? 1u : 0u) | (mz ? 2u : 0u), cor, zf, 0xF, false, 0, 0, 0, 0);
    if (r == G3D_OK) v4_n_lim++;
    return r;
}

static void v4_soltar_tudo(void)
{
    bool algo = v4z[1].usado || v4z[2].usado;
    if (!algo) return;
    if (ligado && terminar(GPU3D_PRAZO_MS) != G3D_OK) klog("[GPU3D] gcn v4: la GPU no termino al soltar lo de v4\n");
    if (v4_n_des || v4_n_lim) v4_detalle("al cerrar");
    if (ligado) { if (v4z[1].usado) soltar(&v4z[1]); if (v4z[2].usado) soltar(&v4z[2]); }
    bool sujo = estado_v4;             /* la GPU sigue con el estado del último dibujo v4: v1-v3 lo reponen al dibujar */
    v4_zerar();
    estado_v4 = sujo;
    tem_alvo = false;      /* el destino era un recurso de v4: quien siga pedirá el suyo */
    est_valido = false;
    v4_n_des = v4_n_lim = v4_n_sub = v4_n_ler = v4_n_prog = v4_n_rech = v4_n_voltas = v4_n_nao = v4_n_mud = v4_n_esp_tex = v4_n_mov = v4_sinc = 0;
}

static const gpu3d_v4_driver_t gcn_v4 = {
    .caps = v4_caps,
    .programa = v4_programa,
    .recurso = v4_recurso,
    .subir = v4_subir,
    .desenhar = v4_desenhar,
    .limpar = v4_limpar,
    .ler = v4_ler,
    .soltar_tudo = v4_soltar_tudo,
};
