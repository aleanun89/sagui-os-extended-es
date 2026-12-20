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
 * los destinos de color, para leerlos deprisa) y la general (programas y el anillo de 4 MB con los vértices, índices,
 * uniformes y tablas de texturas de cada dibujo). D677: y la «grande» (mem.x_*, casi toda la memoria robada en una APU,
 * sin ventana fija: jx_ver), primera opción para texturas, Z y destinos; la general y la legible quedan de reserva. Antes de soltar, reutilizar o escribir algo que la GPU pueda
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
#define V4_BUF_TROZOS  16u                /* D685: trozos de la memoria de los búferes residentes (de V4_BUF_TROZO cada uno) */
#define V4_BUF_TROZO   (16u << 20)        /* = G3D4_BUFER_MAX: un búfer cabe siempre en un trozo */
#define V4_BUF_RESERVA (64u << 20)        /* D685: lo que se deja libre en la zona grande para texturas, Z y destinos */
#define V4_BUF_LIVRES  512u               /* huecos libres por trozo (lista ordenada) */
#define V4_BUF_ZUMBIS  1024u              /* búferes soltados que la GPU aún puede estar leyendo */
#define V4_SLOTS       (G3D4_RECURSOS + G3D4_PROGRAMAS + 1 + (int)V4_BUF_TROZOS)
#define V4S_PROG(i)    (G3D4_RECURSOS + (int)(i))
#define V4S_ANEL       (G3D4_RECURSOS + G3D4_PROGRAMAS)
#define V4S_BUF(i)     (G3D4_RECURSOS + G3D4_PROGRAMAS + 1 + (int)(i))
#define DEP_SEM_BUF    (G4V4_SEM_ATAB << 8)   /* D685: «inicio 28ffc 8000»: sin tabla de atributos ni búferes residentes */
_Static_assert(G4V4_AT_FLOAT == G3D4_AT_FLOAT && G4V4_AT_UNORM8 == G3D4_AT_UNORM8, "D685: formatos de atributo");
_Static_assert(V4_BUF_TROZO >= G3D4_BUFER_MAX, "D685: un bufer cabe en un trozo");
#define V4_ZONA_MIN    (2u << 20)

typedef struct { uint8_t zona; uint32_t off, bytes; } v4bloco_t;         /* zona 0: libre; 1 legible; 2 general; 3 grande (D677) */
typedef struct {
    uint8_t  usado, tipo, zbits, mip_ok, niv_ped;
    uint16_t larg, alt;
    uint32_t alvo_ger;               /* la «generación» (v4_ger) en la que se dibujó en él por última vez */
    g4v4_disp_t d;
} v4r_t;
typedef struct { bool usado; g4v4_cab_t vs, ps; uint32_t off_ps, crc; } v4p_t;   /* crc (D677): del código de las dos etapas */

static v4bloco_t v4b[V4_SLOTS];
static g3d_buffer_t v4z[4];          /* [1] la zona legible (arena_v), [2] la general (arena_g), [3] la grande (D677; sin ventana) */
/* D677: dónde se busca sitio para un bloque, por orden */
#define V4_ONDE_LEG    0                 /* destinos que la CPU lee: legible, general, grande */
#define V4_ONDE_CPU    1                 /* lo que la CPU escribe en cada dibujo (programas, anillo): general, legible */
#define V4_ONDE_GRANDE 2                 /* texturas, Z y destinos: grande, general, legible */
#define V4_HIST        24
typedef struct { uint32_t entrega, prog, modo, n, nverts, natrib, tipo_ind, cor, ze, tex, tex2, larg_tex, alt_tex, niv_tex, z_on, mez, off_vert; } v4hist_t;
static v4hist_t  v4_hist[V4_HIST];
static uint32_t  v4_hist_n;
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
static volatile uint8_t *v4_cpu(int s) { return (volatile uint8_t *)v4z[v4b[s].zona].cpu + v4b[s].off; }   /* solo zonas 1 y 2 */
/* D677: un puntero de la CPU para [off, off + bytes) del bloque s: directo en las zonas 1 y 2; en la grande por la ventana
 * móvil (bytes <= JX_TROZO, válido hasta el siguiente v4_ver). NULL si no se puede. */
static volatile uint8_t *v4_ver(int s, uint32_t off, uint32_t bytes, bool escrita)
{
    if (off > v4b[s].bytes || bytes > v4b[s].bytes - off) return NULL;
    if (v4b[s].zona == 3) return jx_ver(v4_mc(s) + off, bytes, escrita);
    return v4b[s].zona ? v4_cpu(s) + off : NULL;
}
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
    /* D677: la grande, entera (no es de las arenas: nadie más la usa) */
    v4z[3] = (g3d_buffer_t){ 0 };
    if (mem.x_bytes >= (16u << 20)) { v4z[3].usado = true; v4z[3].tipo = G3D_BUF_TEXTURA; v4z[3].gpu = mem.x_mc; v4z[3].bytes = mem.x_bytes; }
    klog("[GPU3D] gcn v4 (D642): zonas de memoria: legible %u KB en el MC %x:%x, general %u KB en %x:%x, grande (D677) %u KB en %x:%x\n",
         (uint32_t)(v4z[1].bytes >> 10), (uint32_t)(v4z[1].gpu >> 32), (uint32_t)v4z[1].gpu, (uint32_t)(v4z[2].bytes >> 10), (uint32_t)(v4z[2].gpu >> 32),
         (uint32_t)v4z[2].gpu, (uint32_t)(v4z[3].bytes >> 10), (uint32_t)(v4z[3].gpu >> 32), (uint32_t)v4z[3].gpu);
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
static bool v4_alocar(int s, uint32_t bytes, int onde)
{
    if (!v4_zonas()) return false;
    switch (onde) {
    case V4_ONDE_LEG: return v4_alocar_em(s, 1, bytes) || v4_alocar_em(s, 2, bytes) || v4_alocar_em(s, 3, bytes);
    case V4_ONDE_CPU: return v4_alocar_em(s, 2, bytes) || v4_alocar_em(s, 1, bytes);
    default:          return v4_alocar_em(s, 3, bytes) || v4_alocar_em(s, 2, bytes) || v4_alocar_em(s, 1, bytes);
    }
}

/* ------------------------------------------------------------------ D685: búferes de vértices residentes
 * Los VBO de la libsgl (GPU3D_OP_V4_BUFER) viven en trozos de 16 MB de la zona grande (hasta V4_BUF_TROZOS, tomados al
 * hacer falta y dejando V4_BUF_RESERVA libre para lo demás); dentro de cada trozo, una lista ordenada de huecos libres
 * (primero que cabe, alineado a 256 bytes, y se juntan al soltar). Un búfer que un dibujo de esta «generación» (v4_ger)
 * puede estar leyendo no se toca: si se reescribe entero se le da sitio nuevo (el viejo queda «zombi» hasta la siguiente
 * espera), si es en parte se espera a la GPU. Las cachés de la GPU (TC L1 y L2) se vacían en cada valla (EOP), así que lo
 * escrito tras una espera es lo que leerá el siguiente dibujo. */
typedef struct { uint8_t vivo, trozo; uint32_t off, tam, ger_uso; } v4buf_t;
typedef struct { uint8_t trozo; uint32_t off, tam, ger; } v4zumbi_t;
static g4v4_faixa_t v4_faixas[V4_BUF_TROZOS][V4_BUF_LIVRES];
static g4v4_livres_t v4_livres[V4_BUF_TROZOS];
static v4buf_t    v4bf[G3D4_BUFERES];
static v4zumbi_t  v4_zumbis[V4_BUF_ZUMBIS];
static uint32_t   v4_nzumbis, v4_ntrozos, v4_bvivos, v4_bkb;
static uint32_t   v4_n_bsub, v4_bsub_kb, v4_n_bren, v4_n_besp, v4_n_bfalta, v4_n_bperd, v4_n_dres, v4_n_ares;
static bool       v4_bfalta_dito;

static int v4_nao(const char *por);
static bool v4_apres_permitida(void);   /* D685 */
static uint32_t v4_apres_n, v4_apres_mal_n;   /* D685: presentaciones directas de un recurso v4, y las que no cuadraron */
static uint64_t v4_buf_mc(const v4buf_t *b) { return v4_mc(V4S_BUF(b->trozo)) + b->off; }

/* Devuelve [off, off + tam) a la lista de su trozo (juntándolo con los vecinos; gcn_v4.c). */
static void v4_livre_por(uint32_t t, uint32_t off, uint32_t tam)
{
    if (!g4v4_livres_por(&v4_livres[t], off, tam)) v4_n_bperd++;   /* la lista está llena: ese hueco se pierde hasta soltar v4 entero */
}

/* Los zombis de generaciones ya terminadas (todos con «todos»: quien llama acaba de esperar a la GPU), a la lista libre. */
static void v4_zumbis_soltar(bool todos)
{
    uint32_t j = 0;
    for (uint32_t i = 0; i < v4_nzumbis; i++) {
        const v4zumbi_t *z = &v4_zumbis[i];
        if (todos || z->ger != v4_ger) v4_livre_por(z->trozo, z->off, z->tam);
        else v4_zumbis[j++] = *z;
    }
    v4_nzumbis = j;
}

/* Un trozo nuevo de la zona grande (si queda V4_BUF_RESERVA libre después). */
static bool v4_buf_trozo_novo(void)
{
    if (v4_ntrozos >= V4_BUF_TROZOS || !v4_zonas() || !v4z[3].usado || v4_livre_grande() < V4_BUF_TROZO + V4_BUF_RESERVA) return false;
    uint32_t t = v4_ntrozos;
    if (!v4_alocar_em(V4S_BUF(t), 3, V4_BUF_TROZO)) return false;
    g4v4_livres_iniciar(&v4_livres[t], v4_faixas[t], V4_BUF_LIVRES, V4_BUF_TROZO);
    v4_ntrozos++;
    klog("[GPU3D] gcn v4 (D685): buferes de vertices residentes: trozo %u de %u MB en el MC %x:%x (quedan %u MB libres en la zona grande)\n",
         t, V4_BUF_TROZO >> 20, (uint32_t)(v4_mc(V4S_BUF(t)) >> 32), (uint32_t)v4_mc(V4S_BUF(t)), v4_livre_grande() >> 20);
    return true;
}

/* Sitio para tam bytes: en un trozo que ya hay, en uno nuevo o, si no, tras esperar a la GPU y soltar los zombis. */
static bool v4_buf_alocar(v4buf_t *b, uint32_t tam)
{
    uint32_t t256 = (tam + 255u) & ~255u;
    for (int intento = 0; intento < 3; intento++) {
        for (uint32_t t = 0; t < v4_ntrozos; t++) {
            uint32_t off;
            if (!g4v4_livres_tomar(&v4_livres[t], t256, &off)) continue;
            *b = (v4buf_t){ 1, (uint8_t)t, off, tam, 0 };
            v4_bvivos++; v4_bkb += t256 >> 10;
            return true;
        }
        if (intento == 0) { if (!v4_buf_trozo_novo()) intento = 1; else continue; }
        if (intento == 1) {
            if (!v4_nzumbis || terminar(GPU3D_PRAZO_MS) != G3D_OK) return false;
            v4_zumbis_soltar(true);
        }
    }
    return false;
}

/* El sitio del búfer, fuera: a la lista libre si ningún dibujo de esta generación lo usa; si no, zombi. */
static void v4_buf_largar(v4buf_t *b)
{
    if (!b->vivo) return;
    uint32_t t256 = (b->tam + 255u) & ~255u;
    v4_bvivos--; v4_bkb -= t256 >> 10;
    if (b->ger_uso != v4_ger) v4_livre_por(b->trozo, b->off, t256);
    else {
        if (v4_nzumbis >= V4_BUF_ZUMBIS && terminar(GPU3D_PRAZO_MS) == G3D_OK) v4_zumbis_soltar(true);
        if (b->ger_uso != v4_ger) v4_livre_por(b->trozo, b->off, t256);      /* la espera de arriba ya lo liberó */
        else if (v4_nzumbis < V4_BUF_ZUMBIS) v4_zumbis[v4_nzumbis++] = (v4zumbi_t){ b->trozo, b->off, t256, b->ger_uso };
        else v4_n_bperd++;          /* la GPU no terminó: se pierde (no se reutiliza mientras pueda leerlo) */
    }
    *b = (v4buf_t){ 0 };
}

/* GPU3D_OP_V4_BUFER (gpu3d.c ya comprobó id, tamaño, rango y la memoria del programa). */
static int v4_bufer(const gpu3d_v4_bufer_t *g)
{
    if (!ligado) return G3D_FALHA;
    if (dep & DEP_SEM_BUF) return G3D_NAO;
    v4buf_t *b = &v4bf[g->id];
    if (v4_nzumbis) v4_zumbis_soltar(false);
    if (b->vivo && (!g->tam || b->tam != g->tam)) v4_buf_largar(b);
    if (!g->tam) return G3D_OK;
    if (b->vivo && g->bytes && b->ger_uso == v4_ger) {
        /* un dibujo pendiente lo lee: entero, a otro sitio (el viejo, zombi); en parte, que la GPU termine antes */
        v4buf_t velho = *b;
        /* revisión: renombrar solo con sitio en la lista de zombis (si no, el hueco viejo se perdía hasta soltar v4 entero;
         * con la lista llena se espera a la GPU, como al escribir una parte) */
        if (!g->desl && g->bytes == b->tam && v4_nzumbis < V4_BUF_ZUMBIS && v4_buf_alocar(b, g->tam)) {
            v4_bvivos--; v4_bkb -= ((velho.tam + 255u) & ~255u) >> 10;      /* el nuevo ya se contó */
            if (velho.ger_uso != v4_ger) v4_livre_por(velho.trozo, velho.off, (velho.tam + 255u) & ~255u);   /* v4_buf_alocar esperó */
            else v4_zumbis[v4_nzumbis++] = (v4zumbi_t){ velho.trozo, velho.off, (velho.tam + 255u) & ~255u, velho.ger_uso };
            v4_n_bren++;
        } else {
            *b = velho;
            v4_n_besp++;
            if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
            if (v4_nzumbis) v4_zumbis_soltar(true);
        }
    }
    if (!b->vivo && !v4_buf_alocar(b, g->tam)) {
        v4_n_bfalta++;
        if (!v4_bfalta_dito) {
            v4_bfalta_dito = true;
            klog("[GPU3D] gcn v4 (D685): sin sitio para un bufer de %u KB (%u buferes vivos, %u KB en %u trozos, %u zombis): esos vertices viajan en cada dibujo\n",
                 g->tam >> 10, v4_bvivos, v4_bkb, v4_ntrozos, v4_nzumbis);
        }
        return G3D_NAO;
    }
    /* los datos, por trozos que quepan en la ventana móvil de la zona grande */
    const uint8_t *o = (const uint8_t *)(uintptr_t)g->dados;
    for (uint32_t i = 0; i < g->bytes;) {
        uint32_t n = g->bytes - i < JX_TROZO ? g->bytes - i : JX_TROZO;
        volatile uint8_t *d = v4_ver(V4S_BUF(b->trozo), b->off + g->desl + i, n, true);
        if (!d) { gcn_gfx_3d_escrito(); v4_buf_largar(b); return v4_nao("la CPU no ve la memoria de un bufer de vertices"); }
        escrever_b(d, o + i, n);
        i += n;
    }
    if (g->bytes) gcn_gfx_3d_escrito();
    v4_n_bsub++; v4_bsub_kb += (g->bytes + 1023u) >> 10;
    return G3D_OK;
}

/* D677: lo libre de la zona grande (toda si v4 aún no la tomó) */
static uint32_t v4_livre_grande(void)
{
    if (!v4z[3].usado) return mem.x_bytes;
    uint32_t u = 0;
    for (int k = 0; k < V4_SLOTS; k++) if (v4b[k].zona == 3) u += v4b[k].bytes;
    return (uint32_t)v4z[3].bytes - u;
}

static void v4_zerar(void)
{
    memset(v4b, 0, sizeof v4b); memset(v4r, 0, sizeof v4r); memset(v4p, 0, sizeof v4p);
    memset(v4bf, 0, sizeof v4bf); memset(v4_livres, 0, sizeof v4_livres);   /* D685: los trozos eran bloques de v4b */
    v4_nzumbis = v4_ntrozos = v4_bvivos = v4_bkb = 0;
    v4_bfalta_dito = false;
    v4z[1] = v4z[2] = v4z[3] = (g3d_buffer_t){ 0 };
    v4_dcor = v4_dze = 0;
    v4_pos = 0;
    estado_v4 = false;
}

static void v4_detalle(const char *fase)
{
    uint32_t usados[4] = { 0, 0, 0, 0 }, nr = 0, np = 0;
    for (int s = 0; s < V4_SLOTS; s++) usados[v4b[s].zona] += v4b[s].bytes;
    for (int i = 0; i < G3D4_RECURSOS; i++) nr += v4r[i].usado;
    for (int i = 0; i < G3D4_PROGRAMAS; i++) np += v4p[i].usado;
    klog("[GPU3D] gcn: 3d, %s: v4 (D642): %s; %u dibujos, %u limpiezas, %u subidas, %u lecturas, %u programas (%u rechazados), %u cambios de destino, "
         "%u esperas por texturas recien dibujadas, %u vueltas del anillo, %u destinos movidos a la zona legible, %u dibujos no hechos (%s); "
         "%u recursos y %u programas vivos; zona legible %u de %u KB, general %u de %u KB, grande %u de %u KB (%u paginas de ventana)\n", fase,
         v4_anunciado ? "preguntado" : "sin preguntar", v4_n_des, v4_n_lim, v4_n_sub, v4_n_ler, v4_n_prog, v4_n_rech, v4_n_mud, v4_n_esp_tex, v4_n_voltas,
         v4_n_mov, v4_n_nao, v4_porque, nr, np, usados[1] >> 10, (uint32_t)(v4z[1].bytes >> 10), usados[2] >> 10, (uint32_t)(v4z[2].bytes >> 10),
         usados[3] >> 10, (uint32_t)(v4z[3].bytes >> 10), n_jx_pags);
    if (v4_apres_n) klog("[GPU3D] gcn: 3d, %s: v4, presentaciones directas (D685): %u, %u con pixeles distintos%s\n", fase, v4_apres_n, v4_apres_mal_n,
                         apres_v4_mal ? " (apagadas)" : "");
    if (v4_n_bsub || v4_n_dres)
        klog("[GPU3D] gcn: 3d, %s: v4, buferes residentes (D685): %u escrituras (%u KB), %u renombrados, %u esperas por escribir en uno en uso, "
             "%u sin sitio, %u huecos perdidos; %u dibujos con %u atributos desde ellos; %u buferes vivos (%u KB) en %u trozos de %u MB, %u zombis\n",
             fase, v4_n_bsub, v4_bsub_kb, v4_n_bren, v4_n_besp, v4_n_bfalta, v4_n_bperd, v4_n_dres, v4_n_ares, v4_bvivos, v4_bkb, v4_ntrozos,
             V4_BUF_TROZO >> 20, v4_nzumbis);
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
                      (dep >> 8) & 0xFFu);
        if (sim) klog("[GPU3D] gcn v4 (D685): buferes de vertices residentes %s\n", (dep & DEP_SEM_BUF) ? "apagados por gpu3d-gcn.conf (8000)" :
                      mem.x_bytes >= V4_BUF_TROZO + V4_BUF_RESERVA ? "anunciados (tabla de atributos)" : "sin anunciar (no hay zona grande con sitio)");
        if (sim) klog("[GPU3D] gcn v4 (D685): presentar a pantalla completa sin volver a la RAM: %s (pantalla en el MC %x:%x, paso %u, %ux%u)\n",
                      v4_apres_permitida() ? "si" : apres_porque, (uint32_t)(mem.tela_mc >> 32), (uint32_t)mem.tela_mc, mem.tela_passo_px, mem.tela_larg, mem.tela_alt);
        if (sim && ((dep >> 16) & 0x1Fu)) klog("[GPU3D] gcn v4: variante de la disposicion de los niveles: %x\n", (dep >> 16) & 0x1Fu);
        if (!sim) klog("[GPU3D] gcn v4 (D642): sin anunciar (%s)\n", !cena_bem ? "la escena del arranque no salio" : (dep & DEP_SEM_V4) ? "lo quita gpu3d-gcn.conf" :
                  "\"inicio 28ffc 40\" en /sistema/conf/gpu3d-gcn.conf lo pide");
    }
    if (!sim) return G3D_NAO;
    /* sin esténcil y sin cubos: la libsgl los dibuja por la CPU. D685: búferes residentes si hay zona grande con sitio
     * (y no los quita «inicio 28ffc 8000»); sin ellos, los programas sin la tabla de atributos (como antes). */
    bool buf = !(dep & DEP_SEM_BUF) && mem.x_bytes >= V4_BUF_TROZO + V4_BUF_RESERVA;
    bool apres = v4_apres_permitida();           /* D685: presentar el framebuffer por defecto directo a la pantalla */
    c->bits = (buf ? G3D4_C_BUFERES : 0u) | (apres ? G3D4_C_APRESENTAR : 0u);
    c->max_lado = MAX_ALVO;
    c->max_bytes = G3D4_BYTES_MAX;
    c->formato = G3D4_FMT_GCN;
    c->formato_info = ((dep >> 8) & 0xFFu) | (buf ? 0u : G4V4_SEM_ATAB);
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
    if (!v4_alocar(V4S_PROG(id), p->off_ps + bp + V4_PAD, V4_ONDE_CPU)) { memset(p, 0, sizeof *p); return v4_nao("sin memoria para un programa"); }
    p->crc = crc32c(crc32c(~0u, v4_cv + sizeof p->vs, bv), v4_cf + sizeof p->ps, bp);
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
        if (!v4_alocar((int)g->id, n.d.passo_px[0] * n.d.filas[0] * (n.zbits == 16 ? 2u : 4u), V4_ONDE_GRANDE)) return v4_nao("sin memoria para un Z");
    } else {
        /* niveles: solo con lados potencia de 2 y de 32 o más (la disposición de los demás no está comprobada, y de los
         * niveles de menos de 4 píxeles tampoco: una textura pequeña se quedaría sin casi ninguno): si no, solo el 0 */
        n.mip_ok = g->niveis > 1u && v4_pot2(g->larg) && v4_pot2(g->alt) && g->larg >= 32u && g->alt >= 32u;
        if (!g4v4_disposicao_v(g->larg, g->alt, n.mip_ok ? g->niveis : 1u, (dep >> 16) & 0x1Fu, &n.d)) return G3D_NAO;
        if (!v4_alocar((int)g->id, n.d.bytes, V4_ONDE_GRANDE)) return v4_nao("sin memoria para una textura o un destino");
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
    const uint8_t *src = (const uint8_t *)(uintptr_t)s->dados;
    int32_t ps = (int32_t)s->passo;
    if (s->invertir) { src += (s->alt - 1u) * s->passo; ps = -ps; }
    /* D677: por trozos de filas (en la zona grande, lo que cabe en la ventana móvil; en las otras da igual) */
    uint32_t pp = x->d.passo_px[s->nivel] * 4u, nb = s->larg * 4u, max = (JX_TROZO - nb) / pp + 1u;
    for (uint32_t j = 0; j < s->alt;) {
        uint32_t fil = s->alt - j < max ? s->alt - j : max;
        volatile uint8_t *d = v4_ver((int)s->id, x->d.off[s->nivel] + ((s->y + j) * x->d.passo_px[s->nivel] + s->x) * 4u, (fil - 1u) * pp + nb, true);
        if (!d) { gcn_gfx_3d_escrito(); return v4_nao("la CPU no ve la memoria de una textura"); }
        for (uint32_t k = 0; k < fil; k++) escrever(d + k * pp, src + (int32_t)(j + k) * ps, nb);
        j += fil;
    }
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
    uint8_t *dest = (uint8_t *)(uintptr_t)l->dest;
    if (v4b[l->rec].zona == 3) {
        /* D677: en la zona grande, por la ventana móvil con caché, trozo a trozo (CLFLUSH antes y después) */
        uint32_t pp = x->d.passo_px[0] * 4u, nb = l->larg * 4u, max = (JX_TROZO - nb) / pp + 1u;
        for (uint32_t j = 0; j < l->alt;) {
            uint32_t fil = l->alt - j < max ? l->alt - j : max, tam = (fil - 1u) * pp + nb;
            const volatile uint8_t *o = v4_ver((int)l->rec, ((l->y + j) * x->d.passo_px[0] + l->x) * 4u, tam, false);
            if (!o) return v4_nao("la CPU no ve la memoria de un destino");
            jx_vaciar(o, tam);
            for (uint32_t k = 0; k < fil; k++) {
                uint32_t *d = (uint32_t *)(void *)(dest + (int32_t)(j + k) * l->passo);
                const volatile uint32_t *f = (const volatile uint32_t *)(o + k * pp);
                for (uint32_t i = 0; i < l->larg; i++) d[i] = f[i];
            }
            jx_vaciar(o, tam);
            j += fil;
        }
    } else {
        const volatile uint32_t *o = v4_vista_ler((int)l->rec, x->d.passo_px[0] * x->d.filas[0] * 4u);
        for (uint32_t j = 0; j < l->alt; j++) {
            uint32_t *d = (uint32_t *)(void *)(dest + (int32_t)j * l->passo);
            const volatile uint32_t *f = o + (l->y + j) * x->d.passo_px[0] + l->x;
            for (uint32_t i = 0; i < l->larg; i++) d[i] = f[i];
        }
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
    volatile uint32_t *d = (volatile uint32_t *)v4_cpu((int)id);
    if (velho.zona == 3) {
        /* D677: desde la zona grande, por la ventana móvil con caché (CLFLUSH antes y después) */
        for (uint32_t off = 0; off < x->d.bytes;) {
            uint32_t n = x->d.bytes - off < JX_TROZO ? x->d.bytes - off : JX_TROZO;
            const volatile uint8_t *o = jx_ver(v4z[3].gpu + velho.off + off, n, false);
            if (!o) { v4b[id] = velho; return; }      /* se queda donde estaba (se lee por la ventana) */
            jx_vaciar(o, n);
            for (uint32_t k = 0; k < n / 4u; k++) d[(off >> 2) + k] = ((const volatile uint32_t *)o)[k];
            jx_vaciar(o, n);
            off += n;
        }
    } else {
        gcn_gfx_3d_invalidar();
        const volatile uint32_t *o = (const volatile uint32_t *)((volatile uint8_t *)v4z[velho.zona].cpu + velho.off);
        for (uint32_t k = 0; k < x->d.bytes / 4u; k++) d[k] = o[k];
    }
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
    /* lo que va al anillo: vértices intercalados (float4 por atributo), índices, uniformes y tablas de texturas. D685: con
     * la tabla de atributos (G4V4_F_ATAB), solo los atributos que no están en un búfer residente, cada uno seguido (comps
     * floats por vértice), los constantes (16 bytes) y la tabla (un V# por atributo). */
    bool atab = (p->vs.flags & G4V4_F_ATAB) != 0u;
    uint32_t nu[2], bytes_v, bytes_i = d->tipo_ind ? d->n * d->tipo_ind : 0u, total, nres = 0;
    if (atab) {
        bytes_v = (16u * d->natrib + 63u) & ~63u;
        for (uint32_t k = 0; k < d->natrib; k++) {
            const gpu3d_v4_atrib_t *a = &d->at[k];
            if (a->ativo == 0u) bytes_v += 64u;
            else if (a->ativo == 1u) {
                if (a->comps < 1u || a->comps > 4u || d->nverts > (V4_ANEL_BYTES / 2u) / 16u) return v4_nao("demasiados vertices para el anillo");
                bytes_v += (d->nverts * a->comps * 4u + 63u) & ~63u;
            } else if (a->ativo == 2u) {
                const v4buf_t *b = &v4bf[a->cte[0] % G3D4_BUFERES];
                uint64_t fim = (uint64_t)a->dados + (uint64_t)(d->nverts - 1u) * a->passo + g4v4_atrib_bytes(a->comps, a->cte[1]);
                if (!b->vivo) return v4_nao("atributo de un bufer residente que no existe");
                if (!g4v4_atrib_bytes(a->comps, a->cte[1]) || a->dados >= b->tam || fim > b->tam) return v4_nao("atributo fuera de su bufer residente");
                nres++;
            } else return v4_nao("atributo que no vale");
        }
        if (bytes_v > V4_ANEL_BYTES / 2u) return v4_nao("demasiados vertices para el anillo");
    } else {
        for (uint32_t k = 0; k < d->natrib; k++) if (d->at[k].ativo > 1u) return v4_nao("bufer residente con un programa sin la tabla de atributos");
        bytes_v = d->nverts * 16u * d->natrib;
        if (d->natrib && d->nverts > (V4_ANEL_BYTES / 2u) / (16u * d->natrib)) return v4_nao("demasiados vertices para el anillo");
    }
    for (int et = 0; et < 2; et++) { const g4v4_cab_t *h = et ? &p->ps : &p->vs; nu[et] = d->nunif[et] < h->nuni ? d->nunif[et] : h->nuni; }
    total = ((bytes_v + 63u) & ~63u) + ((bytes_i + 63u) & ~63u) + ((nu[0] * 16u + 63u) & ~63u) + ((nu[1] * 16u + 63u) & ~63u) + 2u * 256u;
    if (total > V4_ANEL_BYTES) return v4_nao("el dibujo no cabe en el anillo");
    if (!v4b[V4S_ANEL].zona && !v4_alocar(V4S_ANEL, V4_ANEL_BYTES, V4_ONDE_CPU)) return v4_nao("sin memoria para el anillo de los dibujos");
    if (v4_pos + total > V4_ANEL_BYTES) {
        v4_n_voltas++;
        if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;     /* v4_pos vuelve a 0; el destino sigue puesto */
        v4r[d->alvo_cor].alvo_ger = v4_ger;
    }
    if (atab) {
        /* D685: la tabla de V#, uno por atributo */
        static uint32_t vt[G3D4_ATRIBS][4];
        for (uint32_t k = 0; k < d->natrib; k++) {
            const gpu3d_v4_atrib_t *a = &d->at[k];
            uint64_t mc = 0;
            bool ok;
            if (a->ativo == 0u) {
                escrever(v4_anel(16u, &mc), a->cte, 16u);
                ok = g4v4_vdesc_atrib(vt[k], mc, 16u, 0u, 4u, G4V4_AT_FLOAT);
            } else if (a->ativo == 1u) {
                if (a->passo < a->comps * 4u || a->passo > 4096u || (a->passo & 3u) || (a->dados & 3u) ||
                    !usuario_ok((const void *)(uintptr_t)a->dados, (d->nverts - 1u) * a->passo + a->comps * 4u, false)) return v4_nao("atributo fuera de la memoria del programa");
                uint32_t nb = d->nverts * a->comps * 4u;
                volatile uint32_t *w = (volatile uint32_t *)v4_anel(nb, &mc);
                for (uint32_t v = 0; v < d->nverts; v++) {
                    const uint32_t *o = (const uint32_t *)(uintptr_t)(a->dados + v * a->passo);
                    for (uint32_t cc = 0; cc < a->comps; cc++) *w++ = o[cc];
                }
                ok = g4v4_vdesc_atrib(vt[k], mc, nb, a->comps * 4u, a->comps, G4V4_AT_FLOAT);
            } else {
                v4buf_t *b = &v4bf[a->cte[0] % G3D4_BUFERES];
                ok = g4v4_vdesc_atrib(vt[k], v4_buf_mc(b) + a->dados, b->tam - a->dados, a->passo, a->comps, a->cte[1]);
                b->ger_uso = v4_ger;          /* tras la última espera de este dibujo: hasta la siguiente, no se toca */
            }
            if (!ok) return v4_nao(a->ativo == 2u ? "atributo de un bufer residente desalineado" : "atributo que no vale para la GPU (error interno)");
        }
        escrever(v4_anel(16u * d->natrib, &q.vert_mc), vt, 16u * d->natrib);
        q.vert_bytes = 16u * d->natrib;
    } else if (bytes_v) {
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
    /* las cachés de instrucciones y escalar de las CU: tras escribir un programa (D638) y, D677, tras cada espera (el anillo
     * de v4 vuelve a empezar y la K$ pudo guardar tablas de texturas de la vuelta anterior en esas direcciones) */
    if (sh_sujo || kc_sujo) { gcn3d_invalidar_sombras(&lt); sh_sujo = kc_sujo = false; }
    uint32_t n0 = lt.n;                           /* si el dibujo no se monta, lo anterior del lote se queda como estaba */
    if (sinc) gcn_gfx_3d_estat(&lt, false);
    if (!g4v4_desenho(&lt, &q, z != NULL)) { lt.n = n0; lt.erro = false; estado_v4 = true; est_valido = false; return v4_nao("el estado del dibujo no vale (error interno)"); }
    estado_v4 = true;
    est_valido = false;
    modo_v3 = raster3_valido = false;
    v3_pend = false;
    n_desenhos++;
    if (nres) { v4_n_dres++; v4_n_ares += nres; }
    if (!v4_n_des++)
        klog("[GPU3D] gcn v4: primer dibujo: %u %s (modo %u), %u vertices de %u atributos en %x, %u+%u uniformes, %u+%u texturas, destino %ux%u (paso %u)%s, "
             "vista %x %x / %x %x, VS en %x, PS en %x\n", d->n, d->tipo_ind ? "indices" : "vertices", d->modo, d->nverts, d->natrib, (uint32_t)q.vert_mc, nu[0], nu[1],
             p->vs.namost, p->ps.namost, c->larg, c->alt, c->d.passo_px[0], z ? " con Z" : "", q.vp[0], q.vp[1], q.vp[2], q.vp[3], (uint32_t)q.vs_mc, (uint32_t)q.ps_mc);
    TRAZA("dibujo v4: programa %u, %u %s (modo %u), %u vertices, destino %u/%u\n", d->programa, d->n, d->tipo_ind ? "indices" : "vertices", d->modo, d->nverts, d->alvo_cor, d->alvo_ze);
    {   /* D677: a la historia (va al registro si una valla no llega) */
        uint32_t t0 = p->ps.namost ? d->am[1][0].rec : 0u, t1 = p->ps.namost > 1u ? d->am[1][1].rec : 0u;
        const v4r_t *tr = t0 < G3D4_RECURSOS ? &v4r[t0] : &v4r[0];
        v4_hist[v4_hist_n++ % V4_HIST] = (v4hist_t){ n_entregas + 1u, d->programa, d->modo, d->n, d->nverts, d->natrib, d->tipo_ind, d->alvo_cor,
                                                     d->alvo_ze, t0, t1, tr->larg, tr->alt, tr->d.niveis, e->z_on, e->mez_on,
                                                     q.vert_mc ? (uint32_t)(q.vert_mc - v4_mc(V4S_ANEL)) : 0xFFFFFFFFu };
    }
    if ((dep & DEP_V4_SINC_TUDO) && !sinc) {
        /* D677: cada dibujo esperado: si este cuelga la GPU, la historia del registro acaba en él */
        r = terminar(GPU3D_PRAZO_MS);
        if (r != G3D_OK) return r;
        v4r[d->alvo_cor].alvo_ger = v4_ger;
    }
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
    if (r == G3D_OK) {
        v4_n_lim++;
        v4_hist[v4_hist_n++ % V4_HIST] = (v4hist_t){ n_entregas + 1u, 0xFFFFFFFFu, 0, 6, 0, 0, 0, lp->alvo_cor, lp->alvo_ze, 0, 0, 0, 0, 0, mz, 0, 0xFFFFFFFFu };
        if (dep & DEP_V4_SINC_TUDO) r = terminar(GPU3D_PRAZO_MS);
    }
    return r;
}

/* D677: los últimos dibujos y limpiezas v4, al registro, cuando una valla no llega (falhou): la entrega que no terminó
 * es la más alta de las que salen; con «inicio 28ffc 200000» en /sistema/conf/gpu3d-gcn.conf cada dibujo se espera y el
 * último de la lista es el que colgó la GPU. Del programa del último dibujo, además, las primeras palabras de su código
 * (para desensamblarlas en el PC). */
static void v4_historia(const char *por)
{
    if (!v4_hist_n) return;
    uint32_t n = v4_hist_n < V4_HIST ? v4_hist_n : V4_HIST, ultimo = 0xFFFFFFFFu;
    klog("[GPU3D] gcn v4 (D677): %s: los ultimos %u de %u dibujos y limpiezas v4 (el driver lleva %u entregas; las que no terminaron son las ultimas)\n",
         por, n, v4_hist_n, n_entregas);
    for (uint32_t i = v4_hist_n - n; i < v4_hist_n; i++) {
        const v4hist_t *h = &v4_hist[i % V4_HIST];
        if (h->prog == 0xFFFFFFFFu) {
            klog("[GPU3D] gcn v4:  #%u entrega %u: limpieza, destino %u/%u, Z %u\n", i, h->entrega, h->cor, h->ze, h->z_on);
            continue;
        }
        const v4p_t *p = h->prog < G3D4_PROGRAMAS ? &v4p[h->prog] : &v4p[0];
        klog("[GPU3D] gcn v4:  #%u entrega %u: programa %u (VS %u palabras y %u VGPR, PS %u palabras, %u VGPR, banderas %x, %u texturas; crc %x), modo %u, "
             "%u %s, %u vertices x %u atributos (anillo +%x), destino %u/%u, textura %u (%ux%u, %u niveles) y %u, Z %u, mezcla %u\n", i, h->entrega, h->prog,
             p->vs.ndw, p->vs.nvgpr, p->ps.ndw, p->ps.nvgpr, p->ps.flags, p->ps.namost, p->crc, h->modo, h->n, h->tipo_ind ? "indices" : "vertices",
             h->nverts, h->natrib, h->off_vert, h->cor, h->ze, h->tex, h->larg_tex, h->alt_tex, h->niv_tex, h->tex2, h->z_on, h->mez);
        ultimo = h->prog;
    }
    if (ultimo < G3D4_PROGRAMAS && v4p[ultimo].usado && v4b[V4S_PROG(ultimo)].zona) {
        const v4p_t *p = &v4p[ultimo];
        gcn_gfx_3d_invalidar();
        for (int et = 0; et < 2; et++) {
            const volatile uint32_t *w = (const volatile uint32_t *)(v4_cpu(V4S_PROG(ultimo)) + (et ? p->off_ps : 0u));
            uint32_t nw = et ? p->ps.ndw : p->vs.ndw;
            if (nw > 96u) nw = 96u;
            for (uint32_t k = 0; k < nw; k += 8u)
                klog("[GPU3D] gcn v4:  programa %u %s +%u: %x %x %x %x %x %x %x %x\n", ultimo, et ? "PS" : "VS", k, w[k], k + 1u < nw ? w[k + 1u] : 0u,
                     k + 2u < nw ? w[k + 2u] : 0u, k + 3u < nw ? w[k + 3u] : 0u, k + 4u < nw ? w[k + 4u] : 0u, k + 5u < nw ? w[k + 5u] : 0u,
                     k + 6u < nw ? w[k + 6u] : 0u, k + 7u < nw ? w[k + 7u] : 0u);
        }
    }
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
    v4_n_bsub = v4_bsub_kb = v4_n_bren = v4_n_besp = v4_n_bfalta = v4_n_bperd = v4_n_dres = v4_n_ares = 0;
    v4_hist_n = 0;
}

/* ------------------------------------------------------------------ D685: presentar un recurso v4
 * Como la D432 (gcn_apresentar): lo pendiente con su valla, la pantalla como destino de color (sin Z), las bandas negras si
 * se piden y el rectángulo con el recurso como textura, dado la vuelta (su fila 0 es la de abajo de ES 2.0); otra valla
 * esperada y el destino de antes otra vez. Las tres primeras copias 1:1 (y una de cada 512) se comprueban leyendo 64
 * píxeles de la pantalla: si no tiene lo copiado, se apaga (apres_v4_mal) y la libsgl vuelve a leer el cuadro a la RAM. */
/* Un píxel de un recurso de color v4, leído por la CPU (solo para la comprobación). */
static uint32_t v4_px(uint32_t rec, uint32_t x, uint32_t y)
{
    uint32_t off = (y * v4r[rec].d.passo_px[0] + x) * 4u;
    if (v4b[rec].zona == 3) {
        const volatile uint8_t *o = v4_ver((int)rec, off, 4u, false);
        if (!o) return 0xFFFFFFFFu;
        jx_vaciar(o, 4u);
        uint32_t v = *(const volatile uint32_t *)o;
        jx_vaciar(o, 4u);
        return v;
    }
    gcn_gfx_3d_invalidar();
    return *(const volatile uint32_t *)(v4_cpu((int)rec) + off);
}

static bool v4_apres_permitida(void)
{
    if (apres_v4_nao) { apres_porque = "apagado con «acel2d gcn presentar-no»"; return false; }
    if (apres_v4_mal) { apres_porque = "apagado: la comprobacion de una copia no cuadro"; return false; }
    if (dep & DEP_SEM_APRES_V4) { apres_porque = "apagado por gpu3d-gcn.conf (400000)"; return false; }
    return tela_serve_v4();
}

static int v4_apresentar(const g3d_apres_t *p)
{
    uint32_t rec = p->v4rec;
    if (!v4_apres_permitida()) return G3D_NAO;
    if (rec >= G3D4_RECURSOS || !v4_cor(&v4r[rec])) return G3D_NAO;
    const v4r_t *x = &v4r[rec];
    if (p->ox < 0 || p->oy < 0 || p->ol < 1 || p->oa < 1 || p->ox + p->ol > x->larg || p->oy + p->oa > x->alt) return G3D_NAO;
    uint64_t t0 = prazo_tsc();
    /* 1. Lo dibujado hasta ahora, a la memoria. */
    if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
    /* 2. La pantalla como destino (sin Z); el recurso hace de textura por el último hueco, prestado. */
    bool tinha = tem_alvo;
    gcn3d_alvo_t meu = alvo, tl = { mem.tela_mc, mem.tela_passo_px, mem.tela_larg, mem.tela_alt, (mem.tela_alt + 7u) & ~7u, 0, 0, false };
    g3d_buffer_t guardado = b_tex[GPU3D_TEXTURAS - 1];
    int r = G3D_OK;
    if (!garantir(GCN3D_ALVO_DW) || !gcn3d_alvo(&lt, &tl)) return falhou("el destino de la pantalla no se pudo mandar");
    alvo = tl;
    tem_alvo = true;
    est_valido = false;
    raster3_valido = false;
    gcn3d_estado_t e;
    memset(&e, 0, sizeof e);
    e.mascara_cor = 0xF;
    gpu3d_vert_t q[6];
    if (p->flags & G3D_APRES_BANDAS) {
        int rr[4][4], n = g3d_apres_bandas(p, (int)tl.larg, (int)tl.alt, rr);
        if (n) r = por_estado(&e, -1, 0, GCN3D_VS_V1);
        for (int i = 0; i < n && r == G3D_OK; i++) {
            g3d_quad_cor(rr[i][0], rr[i][1], rr[i][2], rr[i][3], 0xFF000000u, q);
            r = vertices(q, 6, GCN3D_VS_V1);
        }
    }
    if (r == G3D_OK) {
        b_tex[GPU3D_TEXTURAS - 1] = (g3d_buffer_t){ true, G3D_BUF_TEXTURA, v4_mc((int)rec), x->d.bytes, NULL, x->d.passo_px[0] * 4u, x->larg, x->alt, 32 };
        e.ps = GCN3D_PS_TEX | GCN3D_PS_SUBST | GCN3D_PS_PREV_A;
        r = por_estado(&e, GPU3D_TEXTURAS - 1, 1u | 1u << 2 | (p->flags & G3D_APRES_LINEAR ? 48u : 0u), GCN3D_VS_V1);
        if (r == G3D_OK) {
            /* el rectángulo en las filas del recurso (de abajo arriba), y las coordenadas v cambiadas: dado la vuelta */
            g3d_apres_t g = *p;
            g.oy = x->alt - p->oy - p->oa;
            g3d_apres_quad(&g, x->larg, x->alt, q);
            uint32_t v0 = q[0].v, v1 = q[2].v;          /* quad6: los vértices 0, 1 y 3 van arriba; 2, 4 y 5 abajo */
            for (int i = 0; i < 6; i++) q[i].v = q[i].v == v0 ? v1 : v0;
            r = vertices(q, 6, GCN3D_VS_V1);
        }
    }
    /* 3. La valla, esperada con plazo: la copia está en la pantalla. */
    if (r == G3D_OK) r = terminar(GPU3D_PRAZO_MS);
    b_tex[GPU3D_TEXTURAS - 1] = guardado;
    est_valido = false;
    if (!ligado) return G3D_FALHA;
    /* 4. El destino de antes (el v4 del programa, o el de v1), para lo que venga. */
    raster3_valido = false;
    if (tinha) {
        alvo = meu;
        if (!garantir(GCN3D_ALVO_DW) || !gcn3d_alvo(&lt, &alvo)) return falhou("el destino del programa no se pudo reponer");
    } else { tem_alvo = false; v4_dcor = v4_dze = 0; }
    if (r != G3D_OK) return r;
    ct.apres++; ct.us_apres += us_de(t0);
    /* Comprobación (las tres primeras y una de cada 512): 64 píxeles de la pantalla contra el recurso. 1:1, iguales; con
     * escala, cada canal entre el menor y el mayor de los cuatro texels que lo rodean (más 2 de margen): así se ve si la
     * pantalla no tiene lo copiado, si es basura o si salió del revés. */
    if ((v4_apres_n < 3u || !(v4_apres_n & 511u)) && video_placa()) {
        const volatile uint32_t *pt = (const volatile uint32_t *)video_placa();
        bool igual = p->ol == p->dl && p->oa == p->da;
        uint32_t dif = 0, lx = 0, ly = 0, lt_ = 0, lf = 0;
        gcn_gfx_3d_invalidar();
        for (uint32_t k = 0; k < 64u; k++) {
            uint32_t cx = (k * 37u + 5u) % (uint32_t)p->dl, cy = (k * 53u + 3u) % (uint32_t)p->da;
            uint32_t a = pt[((uint32_t)p->dy + cy) * mem.tela_passo_px + (uint32_t)p->dx + cx] & 0x00FFFFFFu, b;
            bool mal;
            if (igual) {
                b = v4_px(rec, (uint32_t)p->ox + cx, (uint32_t)x->alt - 1u - ((uint32_t)p->oy + cy)) & 0x00FFFFFFu;
                mal = a != b;
            } else {
                /* el texel de la fuente que cae en el centro de ese píxel de la pantalla, y el siguiente en x e y */
                int32_t u = ((int32_t)(2u * cx + 1u) * p->ol - p->dl) / (2 * p->dl), v = ((int32_t)(2u * cy + 1u) * p->oa - p->da) / (2 * p->da);
                uint32_t sx[2], sy[2], lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 };
                sx[0] = u < 0 ? 0u : (uint32_t)u; sx[1] = sx[0] + 1u < (uint32_t)p->ol ? sx[0] + 1u : sx[0];
                sy[0] = v < 0 ? 0u : (uint32_t)v; sy[1] = sy[0] + 1u < (uint32_t)p->oa ? sy[0] + 1u : sy[0];
                b = 0;
                for (int i = 0; i < 4; i++) {
                    uint32_t t = v4_px(rec, (uint32_t)p->ox + sx[i & 1], (uint32_t)x->alt - 1u - ((uint32_t)p->oy + sy[i >> 1]));
                    if (!i) b = t & 0x00FFFFFFu;
                    for (int c = 0; c < 3; c++) {
                        uint32_t ch = (t >> (8 * c)) & 0xFFu;
                        if (ch < lo[c]) lo[c] = ch;
                        if (ch > hi[c]) hi[c] = ch;
                    }
                }
                mal = false;
                for (int c = 0; c < 3; c++) {
                    uint32_t ch = (a >> (8 * c)) & 0xFFu;
                    if (ch + 2u < lo[c] || ch > hi[c] + 2u) mal = true;
                }
            }
            if (mal && !dif++) { lx = cx; ly = cy; lt_ = a; lf = b; }
        }
        if (dif) { n_apres_mal++; v4_apres_mal_n++; }
        if (dif > 4u) apres_v4_mal = true;          /* unos pocos pueden ser el puntero dibujado encima entre medias */
        if (dif || v4_apres_n < 3u)
            klog("[GPU3D] gcn v4 presentar (D685): comprobacion de la copia %u (%s): %u de 64 pixeles distintos%s (el primero en %u,%u: pantalla %x, recurso %x)\n",
                 v4_apres_n, igual ? "1:1" : "con escala", dif, apres_v4_mal ? ": LA PANTALLA NO TIENE LO COPIADO, se apaga (la libsgl vuelve a leer a la RAM)" : "", lx, ly, lt_, lf);
    }
    if (!v4_apres_n++)
        klog("[GPU3D] gcn v4 presentar (D685): primera copia a la pantalla: recurso %u %dx%d+%d+%d de %ux%u -> pantalla en el MC %x:%x paso %u (%ux%u), "
             "destino %dx%d+%d+%d%s, en %u us\n", rec, p->ol, p->oa, p->ox, p->oy, x->larg, x->alt, (uint32_t)(mem.tela_mc >> 32), (uint32_t)mem.tela_mc,
             mem.tela_passo_px, mem.tela_larg, mem.tela_alt, p->dl, p->da, p->dx, p->dy, p->flags & G3D_APRES_LINEAR ? " bilineal" : "", us_de(t0));
    return G3D_OK;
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
    .bufer = v4_bufer,           /* D685 */
};
