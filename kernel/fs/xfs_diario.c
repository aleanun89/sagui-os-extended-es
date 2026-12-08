// SPDX-License-Identifier: GPL-3.0-only
/* xfs_diario.c - el diario de XFS (D623, fase 2a de docs/xfs.md): reproducirlo al montar y
 * escribir registros (el de desmontar y, en la escritura, uno por transacción).
 *
 * Implementación propia, escrita desde cero con la especificación pública «XFS Algorithms &
 * Data Structures» (capítulo del diario) y comprobada contra diarios escritos por Linux en una
 * máquina virtual (tests/xfs_linux.py) y leídos con xfs_logprint. No se copió ni se tradujo
 * código de Linux ni de xfsprogs (GPL-2.0-only).
 *
 * El diario (interno: bloques [logstart, logstart + logblocks)) es circular, en sectores de 512
 * («BB»). Cada registro empieza con una cabecera (magia FEEDBABE, ciclo, longitud, LSN = ciclo <<
 * 32 | bloque, LSN de la cola) y lleva operaciones («op»: tid, longitud, cliente, marcas). La
 * primera palabra de cada sector de datos se cambia por el número de ciclo al escribir (así se ve
 * qué sectores son de la vuelta actual) y su valor de verdad va en la cabecera. Una transacción es
 * START, una cabecera «TRAN», elementos (cada uno con su formato y sus regiones) y COMMIT; puede
 * repartirse entre registros (CONTINUE / WAS_CONT). Las estructuras de formato de los elementos
 * están en el orden de bytes de la máquina que escribió (little-endian en x86); las regiones de
 * los búferes, en el formato del disco.
 *
 * Reproducción, en dos pasadas desde la cola hasta la cabeza (como describe la especificación):
 *   1. se juntan las cancelaciones de búferes (XFS_BLF_CANCEL) de las transacciones confirmadas;
 *   2. se aplican las transacciones confirmadas: primero los búferes y la creación de inodos
 *      (icreate), luego los inodos y al final las intenciones (EFI/EFD y demás). Un búfer o un
 *      inodo cancelado más adelante no se aplica; en v5, tampoco si el disco ya tiene un LSN igual
 *      o más nuevo. Al aplicar se rehacen el LSN y la suma CRC32C del metadato.
 * Lo reproducido se guarda en memoria (sob_*), encima del disco, y no se graba hasta el final: si
 * algo falla a medias, el disco no se ha tocado. Con un volumen de escritura se graba entero y se
 * escribe el registro de desmontar (diario limpio); si no, se queda en memoria y las lecturas lo
 * ven (el disco no cambia).
 *
 * Lo que no se hace (y deja el volumen en solo lectura, con la reproducción en memoria si se
 * pudo, o sin ella): cuotas (elementos DQUOT y búferes de cuotas), cambio de dueño de un bmbt
 * (swapext), intenciones de rmap/refcount/bmap/atributos/intercambio sin su «hecho», y liberar
 * los extents de una EFI pendiente o los inodos de la lista de desenlazados sin la escritura de
 * xfs_escrita.c. */
#include "xfs_int.h"

/* Tipos de elemento (xfs_log_item type). */
#define LI_EFI      0x1236
#define LI_EFD      0x1237
#define LI_INODE    0x123b
#define LI_BUF      0x123c
#define LI_DQUOT    0x123d
#define LI_QUOTAOFF 0x123e
#define LI_ICREATE  0x123f
#define LI_RUI      0x1240
#define LI_XMD      0x1249

/* Operaciones */
#define CLI_TRANS   0x69
#define CLI_LOG     0xAA
#define OP_START    0x01
#define OP_COMMIT   0x02
#define OP_CONT     0x04
#define OP_WAS_CONT 0x08
#define OP_END      0x10
#define OP_UNMOUNT  0x20

/* blf_flags */
#define BLF_INODE_BUF 0x01
#define BLF_CANCEL    0x02
#define BLF_DQUOTS    (0x04 | 0x08 | 0x10)

/* ilf_fields */
#define ILOG_CORE   0x001
#define ILOG_DDATA  0x002
#define ILOG_DEXT   0x004
#define ILOG_DBROOT 0x008
#define ILOG_DEV    0x010
#define ILOG_UUID   0x020
#define ILOG_ADATA  0x040
#define ILOG_AEXT   0x080
#define ILOG_ABROOT 0x100
#define ILOG_DOWNER 0x200
#define ILOG_AOWNER 0x400

#define TRAN_MAGIA   0x5452414Eu   /* "TRAN" (en el orden de la máquina) */
#define HSIZE_MAX    (256u * 1024u)
#define CAB_CICLO    32768u        /* XLOG_HEADER_CYCLE_SIZE: datos que cubre una cabecera */
#define REGIOES_MAX  1024          /* regiones de un elemento como mucho */
#define MEM_MAX      (48u << 20)   /* memoria para las transacciones abiertas */
#define SOB_MAX      (128u * 1024u)   /* sectores reproducidos como mucho (64 MB) */
#define LIMPAR_MAX   4096          /* BB que se miran tras la cabeza buscando restos de la vuelta actual */

/* ------------------------------------------------------------ sectores reproducidos */

static uint32_t sob_hash(uint64_t s) { return (uint32_t)(s ^ (s >> 10) ^ (s >> 20)) & (SOB_HASH - 1); }

static sob_t *sob_achar(xvol_t *v, uint64_t s)
{
    if (!v->sob) return NULL;
    for (sob_t *o = v->sob[sob_hash(s)]; o; o = o->prox)
        if (o->setor == s) return o;
    return NULL;
}

void xfs_sob_aplicar(xvol_t *v, uint64_t setor, uint32_t n, uint8_t *dst)
{
    for (uint32_t i = 0; i < n; i++) {
        sob_t *o = sob_achar(v, setor + i);
        if (o) memcpy(dst + i * 512, o->d, 512);
    }
}

static int sob_gravar(xvol_t *v, uint64_t setor, uint32_t n, const uint8_t *src)
{
    if (!v->sob) {
        v->sob = kcalloc(SOB_HASH * sizeof(sob_t *));
        if (!v->sob) return ERRO_SEM_MEMORIA;
    }
    for (uint32_t i = 0; i < n; i++) {
        sob_t *o = sob_achar(v, setor + i);
        if (!o) {
            if (v->sob_n >= SOB_MAX || !(o = kmalloc(sizeof *o))) return ERRO_SEM_MEMORIA;
            o->setor = setor + i;
            uint32_t h = sob_hash(o->setor);
            o->prox = v->sob[h];
            v->sob[h] = o;
            v->sob_n++;
        }
        memcpy(o->d, src + i * 512, 512);
    }
    return 0;
}

void xfs_sob_liberar(xvol_t *v)
{
    if (!v->sob) return;
    for (uint32_t h = 0; h < SOB_HASH; h++) {
        sob_t *o = v->sob[h];
        while (o) { sob_t *p = o->prox; kfree(o); o = p; }
    }
    kfree(v->sob);
    v->sob = NULL;
    v->sob_n = 0;
}

/* Graba en el disco todo lo reproducido (sector a sector: la caché de discos los junta). */
static int sob_descarregar(xvol_t *v)
{
    if (!v->sob) return 0;
    for (uint32_t h = 0; h < SOB_HASH; h++)
        for (sob_t *o = v->sob[h]; o; o = o->prox)
            if (xfs_gravar_setores(v, o->setor, 1, o->d) < 0) return ERRO_ACESSO;
    return disco_sincronizar(v->d) < 0 ? ERRO_ACESSO : 0;
}

/* ------------------------------------------------------------ sumas y LSN de los metadatos */

/* El LSN que guarda un metadato v5 (0 = no se sabe: tipo desconocido o sin LSN). */
static uint64_t lsn_do_bloco(const uint8_t *b, uint32_t tam)
{
    if (tam < 64) return 0;
    switch (be32(b)) {
    case SB_MAGIA:   return tam >= 248 ? be64(b + 240) : 0;
    case AGF_MAGIA:  return be64(b + 208);
    case AGI_MAGIA:  return tam >= 328 ? be64(b + 320) : 0;
    case AGFL_MAGIA: return be64(b + 24);
    case AB3B_MAGIA: case AB3C_MAGIA: case IAB3_MAGIA: case FIB3_MAGIA: case RMB3_MAGIA: case R3FC_MAGIA:
        return be64(b + 24);
    case BMA3_MAGIA: return be64(b + 32);
    case DIR_BLOCO_V5: case DIR_DADOS_V5: case DIR_LIVRE_V5: return be64(b + 16);
    case LIGACAO_MAGIA: case ATTR_REMOTO_MAGIA: return be64(b + 48);
    }
    switch (be16(b + 8)) {
    case FOLHA1_V5: case FOLHAN_V5: case NO_DA_V5: case ATTR_FOLHA_V5: return be64(b + 24);
    }
    if (be16(b) == INODE_MAGIA && b[4] == 3 && tam >= 176) return be64(b + 112);
    return 0;
}

static void selar(uint8_t *b, uint32_t tam, uint32_t desl) { ple32(b + desl, xfs_soma(b, tam, desl)); }

bool xfs_carimbar(xvol_t *v, uint8_t *b, uint32_t tam, uint64_t lsn, uint32_t ini, uint32_t fim)
{
    if (!v->v5 || tam < 64) return false;
    uint32_t lsn_d = 0, soma_d = 0, t = tam;
    switch (be32(b)) {
    case SB_MAGIA:   lsn_d = 240; soma_d = 224; t = v->sectsize; break;
    case AGF_MAGIA:  lsn_d = 208; soma_d = 216; t = v->sectsize; break;
    case AGI_MAGIA:  lsn_d = 320; soma_d = 312; t = v->sectsize; break;
    case AGFL_MAGIA: lsn_d = 24;  soma_d = 32;  t = v->sectsize; break;
    case AB3B_MAGIA: case AB3C_MAGIA: case IAB3_MAGIA: case FIB3_MAGIA: case RMB3_MAGIA: case R3FC_MAGIA:
        lsn_d = 24; soma_d = 52; break;
    case BMA3_MAGIA: lsn_d = 32; soma_d = 64; break;
    case DIR_BLOCO_V5: case DIR_DADOS_V5: case DIR_LIVRE_V5: lsn_d = 16; soma_d = 4; break;
    case LIGACAO_MAGIA: case ATTR_REMOTO_MAGIA:
        /* cada bloque del sistema lleva su cabecera y su suma */
        for (uint32_t o = 0; o + v->bs <= tam; o += v->bs) {
            if (be32(b + o) != be32(b)) continue;
            if (lsn) pbe64(b + o + 48, lsn);
            selar(b + o, v->bs, 12);
        }
        return true;
    default:
        switch (be16(b + 8)) {
        case FOLHA1_V5: case FOLHAN_V5: case NO_DA_V5: case ATTR_FOLHA_V5: lsn_d = 24; soma_d = 12; break;
        }
    }
    if (soma_d) {
        if (t > tam) return false;
        if (lsn) pbe64(b + lsn_d, lsn);
        selar(b, t, soma_d);
        return true;
    }
    if (be16(b) == INODE_MAGIA) {   /* búfer de inodos: la suma de cada inodo tocado */
        for (uint32_t o = 0; o + v->isz <= tam; o += v->isz) {
            if (o + v->isz <= ini || o >= fim) continue;
            uint8_t *p = b + o;
            if (be16(p) != INODE_MAGIA || p[4] != 3) continue;
            if (lsn) pbe64(p + 112, lsn);
            selar(p, v->isz, 100);
        }
        return true;
    }
    return false;
}

/* ------------------------------------------------------------ acceso al diario */

typedef struct {
    xvol_t  *v;
    uint64_t base;        /* primer sector del diario */
    uint32_t L;           /* BB del diario */
    uint8_t *s;           /* un sector de trabajo */
} diario_t;

/* "n" BB desde el bloque "blk" del diario (dando la vuelta al final). */
static int dlog_ler(diario_t *g, uint32_t blk, uint32_t n, uint8_t *dst)
{
    while (n) {
        blk %= g->L;
        uint32_t k = g->L - blk < n ? g->L - blk : n;
        if (k > 256) k = 256;
        if (xfs_ler_setores(g->v, g->base + blk, k, dst) < 0) return ERRO_ACESSO;
        dst += k * 512;
        blk += k;
        n -= k;
    }
    return 0;
}

static int dlog_gravar(diario_t *g, uint32_t blk, uint32_t n, const uint8_t *src)
{
    while (n) {
        blk %= g->L;
        uint32_t k = g->L - blk < n ? g->L - blk : n;
        if (xfs_gravar_setores(g->v, g->base + blk, k, src) < 0) return ERRO_ACESSO;
        src += k * 512;
        blk += k;
        n -= k;
    }
    return 0;
}

static int dlog_ciclo(diario_t *g, uint32_t k, uint32_t *ciclo)
{
    if (dlog_ler(g, k, 1, g->s) < 0) return ERRO_ACESSO;
    *ciclo = be32(g->s) == DIARIO_MAGIA ? be32(g->s + 4) : be32(g->s);
    return 0;
}

static int diario_abrir(xvol_t *v, diario_t *g)
{
    memset(g, 0, sizeof *g);
    g->v = v;
    if (!v->logstart || !xfs_fsb_valido(v, v->logstart)) return ERRO_FORMATO;
    g->base = xfs_fsb_setor(v, v->logstart);
    uint64_t L64 = (uint64_t)v->logblocks << (v->blocklog - 9);
    if (!L64 || L64 > 0x7FFFFFFFull || g->base + L64 > v->d->setores) return ERRO_FORMATO;
    g->L = (uint32_t)L64;
    g->s = kmalloc(512);
    return g->s ? 0 : ERRO_SEM_MEMORIA;
}

static void diario_fechar(diario_t *g) { if (g->s) kfree(g->s); g->s = NULL; }

/* La cabeza por los ciclos: el primer BB que ya no es de la vuelta del bloque 0 (0 si toda la
 * vuelta es igual), y el último registro antes de ella. 1 = diario a cero (nada escrito). */
static int diario_cabeca(diario_t *g, uint32_t *cabeca, uint32_t *reg)
{
    uint32_t c0, cl, c;
    if (dlog_ciclo(g, 0, &c0) < 0 || dlog_ciclo(g, g->L - 1, &cl) < 0) return ERRO_ACESSO;
    if (c0 == 0) return 1;
    uint32_t cab = 0;
    if (c0 != cl) {
        uint32_t lo = 0, hi = g->L - 1;
        while (hi - lo > 1) {
            uint32_t m = lo + (hi - lo) / 2;
            if (dlog_ciclo(g, m, &c) < 0) return ERRO_ACESSO;
            if (c == c0) lo = m; else hi = m;
        }
        cab = hi;
    }
    for (uint32_t k = 1; k <= g->L && k <= DIARIO_BUSCA; k++) {
        uint32_t b = (cab + g->L - k) % g->L;
        if (dlog_ler(g, b, 1, g->s) < 0) return ERRO_ACESSO;
        if (be32(g->s) == DIARIO_MAGIA && be32(g->s + 16) == be32(g->s + 4) && be32(g->s + 20) == b) {
            *cabeca = cab;
            *reg = b;
            return 0;
        }
    }
    return ERRO_FORMATO;
}

/* ------------------------------------------------------------ transacciones en reproducción */

typedef struct { uint8_t *d; uint32_t n; } regiao_t;

typedef struct {
    uint16_t  total, n;
    regiao_t *r;
} item_t;

typedef struct trans {
    struct trans *prox;
    uint32_t tid;
    uint64_t lsn;          /* LSN del registro donde empezó */
    uint8_t  cab[16];
    uint32_t cab_n;
    item_t  *itens;
    uint32_t nitens, cap;
} trans_t;

typedef struct { uint64_t blkno; uint32_t len, refs; } cancel_t;

typedef struct {
    uint16_t tipo;          /* tipo de la intención (EFI, RUI, ...) */
    uint64_t id;
    uint32_t n;             /* EFI: extents */
    uint64_t *ini;          /* EFI: (bloque << 24 | ...) no: dos tablas */
    uint32_t *len;
} intencao_t;

typedef struct {
    xvol_t   *v;
    int       passo;
    trans_t  *abertas;
    uint32_t  mem;
    cancel_t *canc;
    uint32_t  ncanc, capcanc;
    intencao_t *int_;
    uint32_t  nint, capint;
    uint32_t  aplicadas, itens_buf, itens_ino, itens_icr, saltados;
    const char *erro;
    uint8_t  *bloco;       /* búfer de trabajo para un metadato (hasta 64 KB) */
} rep_t;

#define REP_ERRO(r, msg) do { if (!(r)->erro) (r)->erro = (msg); } while (0)

static void item_liberar(item_t *it)
{
    if (!it->r) return;
    for (uint32_t i = 0; i < it->n; i++) if (it->r[i].d) kfree(it->r[i].d);
    kfree(it->r);
    it->r = NULL;
}

static void trans_liberar(rep_t *r, trans_t *t)
{
    for (trans_t **p = &r->abertas; *p; p = &(*p)->prox)
        if (*p == t) { *p = t->prox; break; }
    for (uint32_t i = 0; i < t->nitens; i++) item_liberar(&t->itens[i]);
    if (t->itens) kfree(t->itens);
    kfree(t);
}

static item_t *item_novo(rep_t *r, trans_t *t)
{
    if (t->nitens == t->cap) {
        uint32_t cap = t->cap ? t->cap * 2 : 16;
        item_t *n = kcalloc(cap * sizeof *n);
        if (!n) { REP_ERRO(r, "sin memoria"); return NULL; }
        if (t->itens) { memcpy(n, t->itens, t->nitens * sizeof *n); kfree(t->itens); }
        t->itens = n;
        t->cap = cap;
    }
    return &t->itens[t->nitens++];
}

/* Una región nueva de la transacción. */
static void trans_regiao(rep_t *r, trans_t *t, const uint8_t *dp, uint32_t len)
{
    if (!len) return;
    if (t->cab_n < 16 && !t->nitens) {   /* la cabecera TRAN (puede venir partida) */
        if (len > 16 - t->cab_n) { REP_ERRO(r, "cabecera de transacción demasiado larga"); return; }
        memcpy(t->cab + t->cab_n, dp, len);
        t->cab_n += len;
        if (t->cab_n >= 4 && le32(t->cab) != TRAN_MAGIA) REP_ERRO(r, "cabecera de transacción sin la magia TRAN");
        return;
    }
    item_t *it = t->nitens ? &t->itens[t->nitens - 1] : NULL;
    if (!it || (it->total && it->n == it->total)) {
        it = item_novo(r, t);
        if (!it) return;
    }
    if (!it->total) {
        if (len < 4) { REP_ERRO(r, "formato de elemento partido"); return; }
        uint32_t tot = le16(dp + 2);
        if (!tot || tot > REGIOES_MAX) { REP_ERRO(r, "elemento con un número de regiones imposible"); return; }
        it->r = kcalloc(tot * sizeof(regiao_t));
        if (!it->r) { REP_ERRO(r, "sin memoria"); return; }
        it->total = (uint16_t)tot;
    }
    if (r->mem + len > MEM_MAX) { REP_ERRO(r, "transacción demasiado grande para la memoria"); return; }
    uint8_t *c = kmalloc(len);
    if (!c) { REP_ERRO(r, "sin memoria"); return; }
    memcpy(c, dp, len);
    r->mem += len;
    it->r[it->n].d = c;
    it->r[it->n].n = len;
    it->n++;
}

/* Sigue la última región (partida entre registros). */
static void trans_continuar(rep_t *r, trans_t *t, const uint8_t *dp, uint32_t len)
{
    if (!len) return;
    if (t->cab_n < 16 && !t->nitens) { trans_regiao(r, t, dp, len); return; }
    item_t *it = t->nitens ? &t->itens[t->nitens - 1] : NULL;
    if (!it || !it->n) { REP_ERRO(r, "continuación sin región"); return; }
    regiao_t *g = &it->r[it->n - 1];
    if (r->mem + len > MEM_MAX) { REP_ERRO(r, "transacción demasiado grande para la memoria"); return; }
    uint8_t *c = kmalloc(g->n + len);
    if (!c) { REP_ERRO(r, "sin memoria"); return; }
    memcpy(c, g->d, g->n);
    memcpy(c + g->n, dp, len);
    kfree(g->d);
    g->d = c;
    g->n += len;
    r->mem += len;
}

/* ---- tabla de cancelaciones */

static cancel_t *cancel_achar(rep_t *r, uint64_t blkno, uint32_t len)
{
    for (uint32_t i = 0; i < r->ncanc; i++)
        if (r->canc[i].blkno == blkno && r->canc[i].len == len) return &r->canc[i];
    return NULL;
}

static void cancel_somar(rep_t *r, uint64_t blkno, uint32_t len)
{
    cancel_t *c = cancel_achar(r, blkno, len);
    if (c) { c->refs++; return; }
    if (r->ncanc == r->capcanc) {
        uint32_t cap = r->capcanc ? r->capcanc * 2 : 32;
        cancel_t *n = kmalloc(cap * sizeof *n);
        if (!n) { REP_ERRO(r, "sin memoria"); return; }
        if (r->canc) { memcpy(n, r->canc, r->ncanc * sizeof *n); kfree(r->canc); }
        r->canc = n;
        r->capcanc = cap;
    }
    r->canc[r->ncanc].blkno = blkno;
    r->canc[r->ncanc].len = len;
    r->canc[r->ncanc].refs = 1;
    r->ncanc++;
}

/* ¿Hay una cancelación de este búfer aquí o más adelante? */
static bool cancelado(rep_t *r, uint64_t blkno, uint32_t len)
{
    cancel_t *c = cancel_achar(r, blkno, len);
    return c && c->refs;
}

/* ¿Alguna cancelación pendiente se cruza con [blkno, blkno + len)? */
static bool cancelado_cruza(rep_t *r, uint64_t blkno, uint64_t len)
{
    for (uint32_t i = 0; i < r->ncanc; i++)
        if (r->canc[i].refs && r->canc[i].blkno < blkno + len && blkno < r->canc[i].blkno + r->canc[i].len) return true;
    return false;
}

/* ---- intenciones */

static void intencao_nova(rep_t *r, uint16_t tipo, uint64_t id, const uint8_t *d, uint32_t n)
{
    if (r->nint == r->capint) {
        uint32_t cap = r->capint ? r->capint * 2 : 16;
        intencao_t *x = kcalloc(cap * sizeof *x);
        if (!x) { REP_ERRO(r, "sin memoria"); return; }
        if (r->int_) { memcpy(x, r->int_, r->nint * sizeof *x); kfree(r->int_); }
        r->int_ = x;
        r->capint = cap;
    }
    intencao_t *it = &r->int_[r->nint];
    memset(it, 0, sizeof *it);
    it->tipo = tipo;
    it->id = id;
    if (tipo == LI_EFI) {
        /* xfs_efi_log_format: tipo, tamaño, nextents (u32), id (u64) y los extents: (inicio u64,
         * longitud u32), de 16 bytes (con relleno) o de 12 (formato de 32 bits). */
        uint32_t ne = le32(d + 4);
        uint32_t paso = ne && n == 16 + ne * 16 ? 16 : ne && n == 16 + ne * 12 ? 12 : 0;
        if (ne && !paso) { REP_ERRO(r, "EFI con un tamaño que no cuadra"); return; }
        if (ne > 4096) { REP_ERRO(r, "EFI con demasiados extents"); return; }
        it->ini = ne ? kmalloc(ne * sizeof(uint64_t)) : NULL;
        it->len = ne ? kmalloc(ne * sizeof(uint32_t)) : NULL;
        if (ne && (!it->ini || !it->len)) { REP_ERRO(r, "sin memoria"); return; }
        for (uint32_t i = 0; i < ne; i++) {
            it->ini[i] = le64(d + 16 + i * paso);
            it->len[i] = le32(d + 16 + i * paso + 8);
        }
        it->n = ne;
    }
    r->nint++;
}

static void intencao_feita(rep_t *r, uint16_t tipo, uint64_t id)
{
    for (uint32_t i = 0; i < r->nint; i++) {
        intencao_t *it = &r->int_[i];
        if (it->tipo + 1 == tipo && it->id == id) {
            if (it->ini) kfree(it->ini);
            if (it->len) kfree(it->len);
            r->int_[i] = r->int_[--r->nint];
            return;
        }
    }
    /* el «hecho» de una intención anterior a la cola: nada que hacer */
}

/* ------------------------------------------------------------ aplicar elementos */

static int bloco_ler(rep_t *r, uint64_t daddr, uint32_t nbb, uint8_t *dst)
{
    if (daddr + nbb > r->v->d->setores || nbb > 128) { REP_ERRO(r, "búfer fuera del volumen"); return ERRO_ACESSO; }
    if (xfs_ler_setores(r->v, daddr, nbb, dst) < 0) { REP_ERRO(r, "error de lectura"); return ERRO_ACESSO; }
    return 0;
}

static int bloco_gravar(rep_t *r, uint64_t daddr, uint32_t nbb, const uint8_t *src)
{
    if (sob_gravar(r->v, daddr, nbb, src) < 0) { REP_ERRO(r, "demasiados cambios para la memoria"); return ERRO_SEM_MEMORIA; }
    return 0;
}

/* Un búfer (xfs_buf_log_format: tipo, tamaño, marcas, longitud en BB, bloque (i64), tamaño del
 * mapa en palabras de 32 bits y el mapa: un bit por trozo de 128 bytes registrado). */
static void aplicar_buf(rep_t *r, trans_t *t, item_t *it)
{
    const uint8_t *f = it->r[0].d;
    if (it->r[0].n < 20) { REP_ERRO(r, "formato de búfer corto"); return; }
    uint16_t flags = le16(f + 4), nbb = le16(f + 6);
    uint64_t blkno = le64(f + 8);
    uint32_t mapa_n = le32(f + 16);
    if (flags & BLF_CANCEL) {
        cancel_t *c = cancel_achar(r, blkno, nbb);
        if (c && c->refs) c->refs--;
        return;
    }
    if (cancelado(r, blkno, nbb)) { r->saltados++; return; }
    if (flags & BLF_DQUOTS) { REP_ERRO(r, "búfer de cuotas (no soportado)"); return; }
    if (!nbb || nbb > 128 || it->r[0].n < 20 + mapa_n * 4 || mapa_n > 33) { REP_ERRO(r, "formato de búfer estropeado"); return; }
    uint32_t tam = (uint32_t)nbb * 512;
    if (bloco_ler(r, blkno, nbb, r->bloco) < 0) return;
    uint8_t *b = r->bloco;
    if (r->v->v5) {
        uint64_t l = lsn_do_bloco(b, tam);
        if (l && l != NULO64 && l >= t->lsn) { r->saltados++; return; }
    }
    const uint8_t *mapa = f + 20;
    uint32_t bits = mapa_n * 32, reg = 1, ini = 0xFFFFFFFFu, fim = 0;
    for (uint32_t bit = 0; bit < bits; ) {
        if (!(le32(mapa + (bit / 32) * 4) >> (bit % 32) & 1)) { bit++; continue; }
        uint32_t k = bit;
        while (k < bits && (le32(mapa + (k / 32) * 4) >> (k % 32) & 1)) k++;
        if (reg >= it->n) { REP_ERRO(r, "búfer con menos regiones que el mapa"); return; }
        uint32_t desl = bit * 128, n = (k - bit) * 128;
        if (n > it->r[reg].n) n = it->r[reg].n;
        if (desl >= tam) { REP_ERRO(r, "región de búfer fuera del búfer"); return; }
        if (n > tam - desl) n = tam - desl;
        if (flags & BLF_INODE_BUF) {
            /* búfer de inodos: solo los punteros de la lista de desenlazados (di_next_unlinked) */
            for (uint32_t o = 0; o + r->v->isz <= tam; o += r->v->isz) {
                uint32_t p = o + 96;
                if (p >= desl && p + 4 <= desl + n) {
                    memcpy(b + p, it->r[reg].d + (p - desl), 4);
                    if (o < ini) ini = o;
                    if (o + r->v->isz > fim) fim = o + r->v->isz;
                }
            }
        } else {
            memcpy(b + desl, it->r[reg].d, n);
            if (desl < ini) ini = desl;
            if (desl + n > fim) fim = desl + n;
        }
        reg++;
        bit = k;
    }
    if (ini == 0xFFFFFFFFu) return;
    if (r->v->v5) {
        /* un bloque de carpeta repartido en varios tramos: la suma es del bloque entero */
        uint32_t mg = be32(b);
        bool pasta = mg == DIR_BLOCO_V5 || mg == DIR_DADOS_V5 || mg == DIR_LIVRE_V5 ||
                     be16(b + 8) == FOLHA1_V5 || be16(b + 8) == FOLHAN_V5 || be16(b + 8) == NO_DA_V5;
        if (pasta && tam != r->v->dirbs && be16(b + 8) != ATTR_FOLHA_V5) {
            REP_ERRO(r, "bloque de carpeta repartido en el diario (no soportado)");
            return;
        }
        xfs_carimbar(r->v, b, tam, be16(b) == INODE_MAGIA ? 0 : t->lsn, ini, fim);
    }
    if (bloco_gravar(r, blkno, nbb, b) < 0) return;
    r->itens_buf++;
}

/* Campos del inodo del diario (en el orden de la máquina, little-endian) al disco (big-endian),
 * con los mismos desplazamientos. */
static void c16(uint8_t *d, const uint8_t *s, uint32_t o) { pbe16(d + o, le16(s + o)); }
static void c32(uint8_t *d, const uint8_t *s, uint32_t o) { pbe32(d + o, le32(s + o)); }
static void c64(uint8_t *d, const uint8_t *s, uint32_t o) { pbe64(d + o, le64(s + o)); }
static void cdata(uint8_t *d, const uint8_t *s, uint32_t o, bool bigtime)
{
    if (bigtime) c64(d, s, o);
    else { c32(d, s, o); c32(d, s, o + 4); }   /* segundos y nanosegundos, de 32 bits cada uno */
}

/* La raíz de un bmbt registrada como bloque en memoria (cabecera larga, claves y punteros según
 * el tamaño de la región) pasa al formato del inodo (nivel, número, claves y punteros según el
 * tamaño de la bifurcación). */
static bool broot_converter(xvol_t *v, const uint8_t *src, uint32_t n, uint8_t *dst, uint32_t tam)
{
    uint32_t cab = v->bmbt_cab;
    if (n < cab || tam < 4) return false;
    uint32_t nivel = be16(src + 4), nrec = be16(src + 6);
    uint32_t max_s = (n - cab) / 16, max_d = (tam - 4) / 16;
    if (!nivel || nrec > max_s || nrec > max_d) return false;
    memset(dst, 0, tam);
    pbe16(dst, nivel);
    pbe16(dst + 2, nrec);
    memcpy(dst + 4, src + cab, nrec * 8);
    memcpy(dst + 4 + max_d * 8, src + cab + max_s * 8, nrec * 8);
    return true;
}

static void aplicar_inode(rep_t *r, trans_t *t, item_t *it)
{
    xvol_t *v = r->v;
    const uint8_t *f = it->r[0].d;
    uint32_t fn = it->r[0].n;
    /* xfs_inode_log_format: 56 bytes (con relleno de 64 bits) o 52 (formato de 32 bits) */
    if (fn != 56 && fn != 52) { REP_ERRO(r, "formato de inodo de tamaño desconocido"); return; }
    bool l64 = fn == 56;
    uint32_t campos = le32(f + 4);
    uint32_t asize = le16(f + 8), dsize = le16(f + 10);
    uint64_t ino = le64(f + (l64 ? 16 : 12));
    const uint8_t *u = f + (l64 ? 24 : 20);
    uint64_t blkno = le64(f + (l64 ? 40 : 36));
    uint32_t len = le32(f + (l64 ? 48 : 44)), boff = le32(f + (l64 ? 52 : 48));
    if (cancelado(r, blkno, len)) { r->saltados++; return; }
    if (it->n < 2) { REP_ERRO(r, "inodo sin núcleo"); return; }
    if (campos & (ILOG_DOWNER | ILOG_AOWNER)) { REP_ERRO(r, "cambio de dueño de un bmbt (no soportado)"); return; }
    /* el sitio del inodo: el que dice el diario tiene que ser el de su número */
    uint64_t ag = ino >> (v->agblklog + v->inopblog);
    uint64_t bl = (ino >> v->inopblog) & ((1ull << v->agblklog) - 1);
    uint32_t idx = (uint32_t)(ino & ((1u << v->inopblog) - 1));
    if (ag >= v->agcount || bl >= v->agblocks) { REP_ERRO(r, "número de inodo fuera del volumen"); return; }
    uint64_t byte = (xfs_fsb_setor(v, ag << v->agblklog | bl) << 9) + (uint64_t)idx * v->isz;
    if ((blkno << 9) + boff != byte) { REP_ERRO(r, "inodo en un sitio que no es el suyo"); return; }
    uint64_t setor = byte >> 9;
    uint32_t dentro = (uint32_t)(byte & 511), nbb = (dentro + v->isz + 511) / 512;
    if (bloco_ler(r, setor, nbb, r->bloco) < 0) return;
    uint8_t *d = r->bloco + dentro;
    const uint8_t *l = it->r[1].d;
    uint32_t ln = it->r[1].n;
    if (be16(d) != INODE_MAGIA) { REP_ERRO(r, "el inodo del disco no tiene la magia IN"); return; }
    if (ln < 96 || le16(l) != INODE_MAGIA) { REP_ERRO(r, "inodo del diario estropeado"); return; }
    uint8_t versao = l[4];
    uint32_t nucleo = versao == 3 ? 176 : 100;
    if ((versao == 3) != v->v5 || (versao == 3 && ln < 176)) { REP_ERRO(r, "versión de inodo que no cuadra"); return; }
    if (v->v5) {
        uint64_t dl = d[4] == 3 ? be64(d + 112) : 0;
        if (dl && dl != NULO64 && dl >= t->lsn) { r->saltados++; return; }
    } else {
        uint16_t fd = be16(d + 30), fl = le16(l + 30);
        if (fl < fd && !(fd == 0xFFFF && fl < 0x8000)) { r->saltados++; return; }
    }
    uint64_t flags2 = versao == 3 ? le64(l + 120) : 0;
    bool big = (flags2 & DIFLAG2_BIGTIME) != 0;
    /* el núcleo, campo a campo (di_next_unlinked no: va por los búferes de inodos) */
    c16(d, l, 0); c16(d, l, 2); d[4] = l[4]; d[5] = l[5]; c16(d, l, 6);
    c32(d, l, 8); c32(d, l, 12); c32(d, l, 16); c16(d, l, 20); c16(d, l, 22);
    if (versao == 3) c64(d, l, 24);
    else { memset(d + 24, 0, 6); c16(d, l, 30); }
    cdata(d, l, 32, big); cdata(d, l, 40, big); cdata(d, l, 48, big);
    c64(d, l, 56); c64(d, l, 64); c32(d, l, 72); c32(d, l, 76); c16(d, l, 80);
    d[82] = l[82]; d[83] = l[83];
    c32(d, l, 84); c16(d, l, 88); c16(d, l, 90); c32(d, l, 92);
    if (versao == 3) {
        c64(d, l, 104);
        c64(d, l, 120); c32(d, l, 128); memset(d + 132, 0, 12);
        cdata(d, l, 144, big);
        c64(d, l, 152);
        memcpy(d + 160, l + 160, 16);
        if (be64(d + 152) != ino) { REP_ERRO(r, "inodo del diario con otro número"); return; }
    }
    if (ln > nucleo) {   /* lo que pase del núcleo va ya en el formato del disco */
        uint32_t k = ln - nucleo < v->isz - nucleo ? ln - nucleo : v->isz - nucleo;
        memcpy(d + nucleo, l + nucleo, k);
    }
    uint32_t lit = v->isz - nucleo, forkoff = (uint32_t)d[82] << 3;
    if (forkoff >= lit) { REP_ERRO(r, "inodo del diario con forkoff imposible"); return; }
    uint32_t dtam = forkoff ? forkoff : lit, reg = 2;
    if (campos & (ILOG_DDATA | ILOG_DEXT | ILOG_DBROOT)) {
        if (reg >= it->n) { REP_ERRO(r, "inodo sin la región de datos"); return; }
        const uint8_t *s = it->r[reg].d;
        uint32_t n = it->r[reg].n < dsize ? it->r[reg].n : dsize;
        if (campos & ILOG_DBROOT) {
            if (!broot_converter(v, s, n, d + nucleo, dtam)) { REP_ERRO(r, "raíz de bmbt del diario estropeada"); return; }
        } else {
            if (n > dtam) { REP_ERRO(r, "datos del inodo más grandes que la bifurcación"); return; }
            memcpy(d + nucleo, s, n);
        }
        reg++;
    } else if (campos & ILOG_DEV) {
        pbe32(d + nucleo, le32(u));
    }
    if (campos & (ILOG_ADATA | ILOG_AEXT | ILOG_ABROOT)) {
        if (reg >= it->n || !forkoff) { REP_ERRO(r, "inodo sin la región de atributos"); return; }
        const uint8_t *s = it->r[reg].d;
        uint32_t n = it->r[reg].n < asize ? it->r[reg].n : asize, atam = lit - forkoff;
        if (campos & ILOG_ABROOT) {
            if (!broot_converter(v, s, n, d + nucleo + forkoff, atam)) { REP_ERRO(r, "raíz de bmbt de atributos estropeada"); return; }
        } else {
            if (n > atam) { REP_ERRO(r, "atributos más grandes que su bifurcación"); return; }
            memcpy(d + nucleo + forkoff, s, n);
        }
    }
    if (v->v5) {
        pbe64(d + 112, t->lsn);
        selar(d, v->isz, 100);
    }
    if (bloco_gravar(r, setor, nbb, r->bloco) < 0) return;
    r->itens_ino++;
}

/* Creación de un trozo de inodos (xfs_icreate_log: tipo y tamaño en el orden de la máquina; el
 * resto en big-endian: grupo, bloque, número de inodos, tamaño, bloques y generación). */
static void aplicar_icreate(rep_t *r, item_t *it)
{
    xvol_t *v = r->v;
    const uint8_t *f = it->r[0].d;
    if (it->r[0].n < 28) { REP_ERRO(r, "icreate corto"); return; }
    uint32_t ag = be32(f + 4), agbno = be32(f + 8), count = be32(f + 12), isz = be32(f + 16), len = be32(f + 20);
    uint32_t gen = be32(f + 24);
    if (ag >= v->agcount || isz != v->isz || !count || count % (v->bs / v->isz) || len != count / (v->bs / v->isz) ||
        agbno >= v->agblocks || len > v->agblocks - agbno || len > 64) {
        REP_ERRO(r, "icreate estropeado");
        return;
    }
    uint64_t fsb = (uint64_t)ag << v->agblklog | agbno;
    uint64_t setor = xfs_fsb_setor(v, fsb), nbb = (uint64_t)len << (v->blocklog - 9);
    if (cancelado_cruza(r, setor, nbb)) { r->saltados++; return; }
    uint32_t spb = v->bs / 512;
    for (uint32_t k = 0; k < len; k++) {
        uint8_t *b = r->bloco;
        memset(b, 0, v->bs);
        for (uint32_t i = 0; i < v->bs / v->isz; i++) {
            uint8_t *p = b + i * v->isz;
            pbe16(p, INODE_MAGIA);
            p[4] = v->v5 ? 3 : 2;
            pbe32(p + 92, gen);
            pbe32(p + 96, NULO32);
            if (v->v5) {
                uint64_t ino = ((uint64_t)ag << (v->agblklog + v->inopblog)) | ((uint64_t)(agbno + k) << v->inopblog) | i;
                pbe64(p + 152, ino);
                memcpy(p + 160, v->uuid, 16);
                selar(p, v->isz, 100);
            }
        }
        if (bloco_gravar(r, setor + (uint64_t)k * spb, spb, b) < 0) return;
    }
    r->itens_icr++;
}

/* Una transacción confirmada. */
static void trans_confirmar(rep_t *r, trans_t *t)
{
    for (uint32_t i = 0; i < t->nitens; i++)
        if (!t->itens[i].total || t->itens[i].n != t->itens[i].total) { REP_ERRO(r, "elemento incompleto en una transacción confirmada"); return; }
    if (r->passo == 1) {
        for (uint32_t i = 0; i < t->nitens; i++) {
            item_t *it = &t->itens[i];
            const uint8_t *f = it->r[0].d;
            if (le16(f) == LI_BUF && it->r[0].n >= 16 && (le16(f + 4) & BLF_CANCEL)) cancel_somar(r, le64(f + 8), le16(f + 6));
        }
        return;
    }
    /* paso 2, en orden: búferes e icreate; búferes de inodos; inodos; el resto; cancelaciones */
    for (int fase = 0; fase < 5 && !r->erro; fase++) {
        for (uint32_t i = 0; i < t->nitens && !r->erro; i++) {
            item_t *it = &t->itens[i];
            const uint8_t *f = it->r[0].d;
            uint16_t tipo = le16(f);
            uint16_t bf = tipo == LI_BUF && it->r[0].n >= 6 ? le16(f + 4) : 0;
            int minha;
            if (tipo == LI_BUF) minha = (bf & BLF_CANCEL) ? 4 : (bf & BLF_INODE_BUF) ? 1 : 0;
            else if (tipo == LI_ICREATE) minha = 0;
            else if (tipo == LI_INODE) minha = 2;
            else minha = 3;
            if (minha != fase) continue;
            switch (tipo) {
            case LI_BUF:     aplicar_buf(r, t, it); break;
            case LI_ICREATE: aplicar_icreate(r, it); break;
            case LI_INODE:   aplicar_inode(r, t, it); break;
            case LI_DQUOT:   REP_ERRO(r, "cuotas en el diario (no soportado)"); break;
            case LI_QUOTAOFF: break;
            default:
                if ((tipo == LI_EFI || tipo == LI_EFD || (tipo >= LI_RUI && tipo <= LI_XMD)) && it->r[0].n >= 16) {
                    /* intención (EFI, RUI, CUI, BUI, ATTRI, XMI) o su «hecho» (el tipo siguiente) */
                    bool feito = tipo == LI_EFD || (tipo >= LI_RUI && ((tipo - LI_RUI) & 1));
                    if (feito) intencao_feita(r, tipo, le64(f + 8));
                    else intencao_nova(r, tipo, le64(f + 8), f, it->r[0].n);
                } else REP_ERRO(r, "elemento de diario desconocido");
            }
        }
    }
    r->aplicadas++;
}

/* ------------------------------------------------------------ recorrido del diario */

static trans_t *trans_achar(rep_t *r, uint32_t tid)
{
    for (trans_t *t = r->abertas; t; t = t->prox) if (t->tid == tid) return t;
    return NULL;
}

/* Las operaciones de un registro ya desempaquetado. */
static void registro_ops(rep_t *r, const uint8_t *dp, uint32_t len, uint32_t nops, uint64_t lsn)
{
    uint32_t off = 0;
    for (uint32_t k = 0; k < nops && !r->erro; k++) {
        if (off + 12 > len) { REP_ERRO(r, "operación fuera del registro"); return; }
        uint32_t tid = be32(dp + off), n = be32(dp + off + 4);
        uint8_t cli = dp[off + 8], fl = dp[off + 9];
        off += 12;
        if (n > len - off) { REP_ERRO(r, "operación más larga que el registro"); return; }
        const uint8_t *d = dp + off;
        off += n;
        if (cli == CLI_LOG) continue;   /* registro de desmontar */
        if (cli != CLI_TRANS) { REP_ERRO(r, "operación de un cliente desconocido"); return; }
        trans_t *t = trans_achar(r, tid);
        if (!t) {
            if (!(fl & OP_START)) continue;   /* empezó antes de la cola: ya está en su sitio */
            t = kcalloc(sizeof *t);
            if (!t) { REP_ERRO(r, "sin memoria"); return; }
            t->tid = tid;
            t->lsn = lsn;
            t->prox = r->abertas;
            r->abertas = t;
            continue;
        }
        uint8_t f2 = fl & (uint8_t)~OP_END;
        if (f2 & OP_WAS_CONT) f2 &= (uint8_t)~OP_CONT;
        switch (f2) {
        case 0: case OP_CONT: trans_regiao(r, t, d, n); break;
        case OP_WAS_CONT:     trans_continuar(r, t, d, n); break;
        case OP_COMMIT:       trans_confirmar(r, t); trans_liberar(r, t); break;
        case OP_UNMOUNT:      trans_liberar(r, t); break;
        default:              REP_ERRO(r, "marcas de operación imposibles"); return;
        }
    }
}

typedef struct {
    uint32_t cab, ciclo;   /* dónde acabó el recorrido (la cabeza de verdad) */
    uint32_t ant;          /* último registro bueno */
    uint32_t hsize;
    uint32_t transacoes;   /* operaciones de transacción vistas (0 = solo desmontar) */
    bool     ok;
} percurso_t;

/* Recorre los registros desde la cola (bloque, ciclo) y para en el primero que no es válido
 * (ciclo, LSN, sumas). Con "r", entrega las operaciones a la reproducción. */
static int percorrer(diario_t *g, uint32_t cauda, uint32_t ciclo, rep_t *r, percurso_t *pc)
{
    xvol_t *v = g->v;
    uint32_t pos = cauda, feito = 0;
    uint8_t *reg = kmalloc(HSIZE_MAX + 8 * 512);
    if (!reg) return ERRO_SEM_MEMORIA;
    memset(pc, 0, sizeof *pc);
    pc->ant = 0xFFFFFFFFu;
    pc->hsize = CAB_CICLO;
    while (feito < g->L && (!r || !r->erro)) {
        uint8_t *h = reg;
        if (dlog_ler(g, pos, 1, h) < 0) { kfree(reg); return ERRO_ACESSO; }
        if (be32(h) != DIARIO_MAGIA || be32(h + 4) != ciclo || be64(h + 16) != ((uint64_t)ciclo << 32 | pos)) break;
        uint32_t ver = be32(h + 8), hlen = be32(h + 12), nops = be32(h + 40), hsize = be32(h + 320);
        if (ver != 1 && ver != 2) break;
        uint32_t hblks = 1;
        if (ver == 2) {
            if (hsize < 512 || hsize > HSIZE_MAX || hsize % 512) break;
            hblks = (hsize + CAB_CICLO - 1) / CAB_CICLO;
        } else hsize = CAB_CICLO;
        if (hlen > hsize || hlen > HSIZE_MAX) break;
        uint32_t bblks = (hlen + 511) / 512;
        if (feito + hblks + bblks > g->L) break;
        if (dlog_ler(g, pos + 1, hblks - 1 + bblks, h + 512) < 0) { kfree(reg); return ERRO_ACESSO; }
        bool bom = true;
        for (uint32_t k = 1; k < hblks + bblks && bom; k++) {
            uint32_t esperado = ciclo + (pos + k >= g->L ? 1 : 0);
            if (be32(h + k * 512) != esperado) bom = false;
        }
        if (!bom) break;
        uint8_t *dp = h + hblks * 512;
        uint32_t crc = le32(h + 32);
        if (crc) {
            uint8_t z[328];
            memcpy(z, h, 328);
            memset(z + 32, 0, 4);
            uint32_t c = crc32c(0xFFFFFFFFu, z, 328);
            for (uint32_t k = 1; k < hblks; k++) c = crc32c(c, h + k * 512, 260);
            c = crc32c(c, dp, hlen);
            if (~c != crc) {
                klog("[XFS] %s: registro del diario en %u con la suma mal: ahí acaba\n", v->d->nome, pos);
                break;
            }
        }
        /* desempaquetar: la primera palabra de cada BB de datos vuelve de la cabecera */
        for (uint32_t i = 0; i < bblks; i++) {
            const uint8_t *src = i < 64 ? h + 44 + i * 4 : h + (i / 64) * 512 + 4 + (i % 64) * 4;
            if (i >= 64 && i / 64 >= hblks) { bom = false; break; }
            memcpy(dp + i * 512, src, 4);
        }
        if (!bom) break;
        if (r) registro_ops(r, dp, hlen, nops, (uint64_t)ciclo << 32 | pos);
        else {   /* solo mirar si hay algo más que registros de desmontar */
            uint32_t off = 0;
            for (uint32_t k = 0; k < nops && off + 12 <= hlen; k++) {
                if (dp[off + 8] == CLI_TRANS) pc->transacoes++;
                off += 12 + be32(dp + off + 4);
            }
        }
        pc->ant = pos;
        pc->hsize = hsize;
        feito += hblks + bblks;
        pos += hblks + bblks;
        if (pos >= g->L) { pos -= g->L; ciclo++; }
    }
    kfree(reg);
    pc->cab = pos;
    pc->ciclo = ciclo;
    pc->ok = true;
    return 0;
}

/* ------------------------------------------------------------ escritura de registros */

#define FMT_LINUX_LE 1

/* Escribe un registro en la cabeza: "dados" son las operaciones ya formateadas ("nops"). La cola
 * es el propio registro (todo lo anterior ya está en su sitio). Devuelve su LSN en *lsn. */
static int registro_gravar(xvol_t *v, diario_t *g, const uint8_t *dados, uint32_t len, uint32_t nops, uint64_t cauda,
                           uint64_t *lsn)
{
    if (len > CAB_CICLO) return ERRO_LIMITE;
    uint32_t unid = 512;
    if (v->logsunit > 512) unid = v->logsunit;
    uint32_t total = (512 + len + unid - 1) / unid * unid;   /* cabecera + datos, redondeado */
    uint32_t bblks = total / 512 - 1, hlen = bblks * 512;
    if (total / 512 >= g->L) return ERRO_LIMITE;
    uint8_t *b = kcalloc(total);
    if (!b) return ERRO_SEM_MEMORIA;
    uint8_t *dp = b + 512;
    memcpy(dp, dados, len);
    uint32_t pos = v->log_cab, ciclo = v->log_ciclo;
    for (uint32_t i = 0; i < bblks; i++) {   /* empaquetar: la primera palabra de cada BB, el ciclo */
        memcpy(b + 44 + i * 4, dp + i * 512, 4);
        pbe32(dp + i * 512, ciclo + (pos + 1 + i >= g->L ? 1 : 0));
    }
    uint64_t l = (uint64_t)ciclo << 32 | pos;
    pbe32(b, DIARIO_MAGIA);
    pbe32(b + 4, ciclo);
    pbe32(b + 8, 2);
    pbe32(b + 12, hlen);
    pbe64(b + 16, l);
    pbe64(b + 24, cauda ? cauda : l);
    pbe32(b + 36, v->log_ant);
    pbe32(b + 40, nops);
    pbe32(b + 300, FMT_LINUX_LE);
    memcpy(b + 304, v->sb_uuid, 16);
    pbe32(b + 320, CAB_CICLO);
    uint32_t c = crc32c(0xFFFFFFFFu, b, 328);
    c = crc32c(c, dp, hlen);
    ple32(b + 32, ~c);
    int r = dlog_gravar(g, pos, total / 512, b);
    kfree(b);
    if (r < 0) return r;
    v->log_ant = pos;
    pos += total / 512;
    if (pos >= g->L) { pos -= g->L; ciclo++; }
    v->log_cab = pos;
    v->log_ciclo = ciclo;
    if (lsn) *lsn = l;
    return 0;
}

/* Tras la cabeza puede haber restos de la vuelta actual (registros escritos a medias antes de un
 * corte): se marcan con la vuelta anterior, para que la búsqueda de la cabeza no los tome por
 * buenos cuando se escriba detrás. */
static int limpar_futuro(xvol_t *v, diario_t *g)
{
    uint32_t pos = v->log_cab, ciclo = v->log_ciclo;
    uint32_t n = g->L - pos < LIMPAR_MAX ? g->L - pos : LIMPAR_MAX;
    uint8_t *b = kmalloc(64 * 512);
    if (!b) return ERRO_SEM_MEMORIA;
    int res = 0;
    for (uint32_t i = 0; i < n && !res; ) {
        uint32_t k = n - i < 64 ? n - i : 64;
        if (dlog_ler(g, pos + i, k, b) < 0) { res = ERRO_ACESSO; break; }
        bool mudou = false;
        for (uint32_t j = 0; j < k; j++) {
            uint8_t *s = b + j * 512;
            uint32_t c = be32(s) == DIARIO_MAGIA ? be32(s + 4) : be32(s);
            if (c != ciclo) continue;
            memset(s, 0, 512);
            pbe32(s, DIARIO_MAGIA);
            pbe32(s + 4, ciclo - 1);
            pbe32(s + 8, 2);
            pbe64(s + 16, (uint64_t)(ciclo - 1) << 32 | (pos + i + j));
            pbe64(s + 24, (uint64_t)ciclo << 32 | v->log_cab);
            pbe32(s + 300, FMT_LINUX_LE);
            memcpy(s + 304, v->sb_uuid, 16);
            mudou = true;
        }
        if (mudou && dlog_gravar(g, pos + i, k, b) < 0) res = ERRO_ACESSO;
        i += k;
    }
    kfree(b);
    return res;
}

int xfs_diario_desmontar(xvol_t *v)
{
    if (!v->diario_ok) return ERRO_ACESSO;
    diario_t g;
    int r = diario_abrir(v, &g);
    if (r < 0) return r;
    uint8_t op[20];
    memset(op, 0, sizeof op);
    pbe32(op, 0xB0C0D0D0u);       /* tid del registro de desmontar (cualquiera vale) */
    pbe32(op + 4, 8);
    op[8] = CLI_LOG;
    op[9] = OP_UNMOUNT;
    ple16(op + 12, 0x556E);       /* XLOG_UNMOUNT_TYPE, en el orden de la máquina */
    r = registro_gravar(v, &g, op, sizeof op, 1, 0, NULL);
    if (r == 0 && disco_sincronizar(v->d) < 0) r = ERRO_ACESSO;
    diario_fechar(&g);
    return r;
}

/* ------------------------------------------------------------ contadores del superbloque */

/* Los contadores del superbloque sumando los de los grupos (con lazysbcount, los del superbloque
 * solo valen tras desmontar bien): inodos, inodos libres y bloques libres (los del árbol de libres
 * y la AGFL cuentan como libres). *desl = alguna AGI tiene inodos desenlazados pendientes. */
int xfs_contadores(xvol_t *v, uint64_t *ic, uint64_t *ifree, uint64_t *fd, bool *desl)
{
    uint8_t *b = kmalloc(v->sectsize * 2);
    if (!b) return ERRO_SEM_MEMORIA;
    *ic = *ifree = *fd = 0;
    if (desl) *desl = false;
    uint32_t ss = v->sectsize / 512;
    int r = 0;
    for (uint32_t ag = 0; ag < v->agcount && !r; ag++) {
        uint64_t s0 = xfs_fsb_setor(v, (uint64_t)ag << v->agblklog);
        if (xfs_ler_setores(v, s0 + ss, 2 * ss, b) < 0) { r = ERRO_ACESSO; break; }
        const uint8_t *agf = b, *agi = b + v->sectsize;
        if (be32(agf) != AGF_MAGIA || be32(agi) != AGI_MAGIA || be32(agf + 8) != ag || be32(agi + 8) != ag) {
            r = xfs_corrompido(v, "cabecera de grupo", ag);
            break;
        }
        *fd += (uint64_t)be32(agf + 52) + be32(agf + 48) + be32(agf + 60);
        *ic += be32(agi + 16);
        *ifree += be32(agi + 28);
        if (desl)
            for (uint32_t k = 0; k < 64; k++) if (be32(agi + 40 + k * 4) != NULO32) *desl = true;
    }
    kfree(b);
    return r;
}

/* Pone los contadores en el superbloque reproducido (en memoria, con lo demás). */
static int sb_contadores(xvol_t *v, bool *desl)
{
    uint64_t ic, ifr, fd;
    int r = xfs_contadores(v, &ic, &ifr, &fd, desl);
    if (r < 0) return r;
    uint8_t *b = kmalloc(v->sectsize);
    if (!b) return ERRO_SEM_MEMORIA;
    uint32_t ss = v->sectsize / 512;
    r = xfs_ler_setores(v, 0, ss, b);
    if (r == 0 && (be64(b + 128) != ic || be64(b + 136) != ifr || be64(b + 144) != fd)) {
        pbe64(b + 128, ic);
        pbe64(b + 136, ifr);
        pbe64(b + 144, fd);
        if (v->v5) xfs_carimbar(v, b, v->sectsize, 0, 0, 0);
        r = sob_gravar(v, 0, ss, b);
    }
    kfree(b);
    return r;
}

/* ------------------------------------------------------------ reproducir */

static void rep_liberar(rep_t *r)
{
    while (r->abertas) trans_liberar(r, r->abertas);
    if (r->canc) kfree(r->canc);
    for (uint32_t i = 0; i < r->nint; i++) {
        if (r->int_[i].ini) kfree(r->int_[i].ini);
        if (r->int_[i].len) kfree(r->int_[i].len);
    }
    if (r->int_) kfree(r->int_);
    if (r->bloco) kfree(r->bloco);
    r->canc = NULL; r->int_ = NULL; r->bloco = NULL;
}

int xfs_diario_reproduzir(xvol_t *v, bool gravar, char *motivo, size_t max)
{
    if (motivo && max) motivo[0] = 0;
    v->diario_ok = false;
    if (!v->logstart) return DIARIO_EXTERNO;
    diario_t g;
    int e = diario_abrir(v, &g);
    if (e < 0) { snformatar(motivo, max, "diario fuera del volumen"); return DIARIO_FALHOU; }
    uint32_t cabeca = 0, ult = 0;
    e = diario_cabeca(&g, &cabeca, &ult);
    if (e == 1) {   /* diario a cero: la cabeza es el bloque 0 de la vuelta 1 */
        v->log_cab = 0; v->log_ciclo = 1; v->log_ant = 0; v->diario_ok = true;
        diario_fechar(&g);
        return DIARIO_LIMPO;
    }
    if (e < 0) { diario_fechar(&g); snformatar(motivo, max, "no se encuentra la cabeza del diario"); return DIARIO_FALHOU; }
    if (dlog_ler(&g, ult, 1, g.s) < 0) { diario_fechar(&g); snformatar(motivo, max, "error de lectura"); return DIARIO_FALHOU; }
    uint64_t cauda = be64(g.s + 24);
    uint32_t c_blk = (uint32_t)cauda, c_cic = (uint32_t)(cauda >> 32);
    if (c_blk >= g.L || !c_cic) { diario_fechar(&g); snformatar(motivo, max, "cola del diario imposible"); return DIARIO_FALHOU; }
    if (be32(g.s + 300) != FMT_LINUX_LE && v->v5) {
        diario_fechar(&g);
        snformatar(motivo, max, "diario escrito por una máquina de otro orden de bytes");
        return DIARIO_FALHOU;
    }
    /* si el último registro es el de desmontar y la cabeza está justo detrás, el diario está limpio
     * (su cola puede apuntar más atrás, a registros ya en su sitio): se recorre solo él */
    uint32_t ult_ciclo = be32(g.s + 4);
    bool desm = false;
    {
        uint32_t hs = be32(g.s + 320), hl = be32(g.s + 12), hb = 1;
        if (be32(g.s + 8) == 2 && hs > CAB_CICLO && hs <= HSIZE_MAX) hb = (hs + CAB_CICLO - 1) / CAB_CICLO;
        uint32_t fim = (uint32_t)(((uint64_t)ult + hb + (hl + 511) / 512) % g.L);
        uint8_t *op = kmalloc(512);
        if (op && be32(g.s + 40) == 1 && fim == cabeca && hl >= 12 && dlog_ler(&g, ult + hb, 1, op) == 0 &&
            op[8] == CLI_LOG && (op[9] & OP_UNMOUNT)) {
            c_blk = ult;
            c_cic = ult_ciclo;
            desm = true;
        }
        if (op) kfree(op);
    }
    percurso_t pc;
    e = percorrer(&g, c_blk, c_cic, NULL, &pc);
    if (e < 0) { diario_fechar(&g); snformatar(motivo, max, "error al leer el diario"); return DIARIO_FALHOU; }
    v->log_cab = pc.cab; v->log_ciclo = pc.ciclo; v->log_ant = pc.ant == 0xFFFFFFFFu ? ult : pc.ant;
    v->log_hsize = pc.hsize;
    if (!pc.transacoes) {   /* solo registros de desmontar: limpio */
        if (!desm) klog("[XFS] %s: el diario no acaba con el registro de desmontar, pero no hay nada que reproducir\n", v->d->nome);
        v->diario_ok = true;
        diario_fechar(&g);
        return DIARIO_LIMPO;
    }
    if (v->log_incompat & ~3u) {   /* conocidas: atributos e intercambios en el diario */
        diario_fechar(&g);
        snformatar(motivo, max, "el diario usa funciones nuevas (log_incompat 0x%x)", v->log_incompat);
        return DIARIO_FALHOU;
    }
    /* las dos pasadas */
    rep_t r;
    memset(&r, 0, sizeof r);
    r.v = v;
    r.bloco = kmalloc(65536);
    if (!r.bloco) { diario_fechar(&g); snformatar(motivo, max, "sin memoria"); return DIARIO_FALHOU; }
    percurso_t p2;
    for (r.passo = 1; r.passo <= 2 && !r.erro; r.passo++) {
        while (r.abertas) trans_liberar(&r, r.abertas);
        r.mem = 0;
        if (percorrer(&g, c_blk, c_cic, &r, &p2) < 0) REP_ERRO(&r, "error al leer el diario");
        else if (p2.cab != pc.cab || p2.ciclo != pc.ciclo) REP_ERRO(&r, "el diario cambió entre las dos pasadas");
    }
    int res;
    uint32_t efis = 0, outras = 0;
    for (uint32_t i = 0; i < r.nint; i++) { if (r.int_[i].tipo == LI_EFI) efis++; else outras++; }
    klog("[XFS] %s: diario de %u a %u (vuelta %u): %u transacciones, %u búferes, %u inodos, %u icreate, %u saltados, "
         "%u EFI y %u intenciones pendientes, %u sectores cambiados%s%s\n",
         v->d->nome, c_blk, pc.cab, pc.ciclo, r.aplicadas, r.itens_buf, r.itens_ino, r.itens_icr, r.saltados, efis, outras,
         v->sob_n, r.erro ? ": " : "", r.erro ? r.erro : "");
    bool desl = false;
    if (!r.erro && sb_contadores(v, &desl) < 0) REP_ERRO(&r, "no se pudieron sumar los contadores de los grupos");
    if (r.erro) {
        snformatar(motivo, max, "%s", r.erro);
        xfs_sob_liberar(v);
        res = DIARIO_FALHOU;
    } else if (!gravar || efis || outras || desl) {
        /* en memoria: las lecturas lo ven, el disco no cambia */
        if (gravar) snformatar(motivo, max, efis ? "quedan extents por liberar (EFI)" : outras ? "quedan intenciones pendientes" :
                               "quedan inodos borrados por liberar");
        res = DIARIO_SO_MEMORIA;
    } else {
        /* al disco: primero lo reproducido, luego se limpia lo que haya tras la cabeza y el registro
         * de desmontar. Si se corta antes, el diario sigue sucio y se reproduce otra vez igual. */
        v->diario_ok = true;
        if (sob_descarregar(v) < 0 || limpar_futuro(v, &g) < 0 || disco_sincronizar(v->d) < 0) {
            snformatar(motivo, max, "error al grabar lo reproducido");
            v->diario_ok = false;
            res = DIARIO_FALHOU;
        } else {
            xfs_sob_liberar(v);
            diario_fechar(&g);
            rep_liberar(&r);
            return xfs_diario_desmontar(v) < 0 ? DIARIO_FALHOU : DIARIO_REPRODUZIDO;
        }
        xfs_sob_liberar(v);
    }
    rep_liberar(&r);
    diario_fechar(&g);
    return res;
}

/* Prepara el diario para escribir (montaje de escritura con el diario limpio): limpia los restos
 * de la vuelta actual tras la cabeza. */
int xfs_diario_preparar(xvol_t *v)
{
    if (!v->diario_ok) return ERRO_ACESSO;
    diario_t g;
    int r = diario_abrir(v, &g);
    if (r < 0) return r;
    r = limpar_futuro(v, &g);
    if (r == 0 && disco_sincronizar(v->d) < 0) r = ERRO_ACESSO;
    diario_fechar(&g);
    return r;
}

/* ------------------------------------------------------------ transacciones (fase 2b) */

int xfs_tx_comecar(xvol_t *v)
{
    if (v->erro_grave) return ERRO_ACESSO;
    if (v->tx) return xfs_corrompido(v, "transacción anidada", 0);
    xtx_t *t = kcalloc(sizeof *t);
    if (!t) return ERRO_SEM_MEMORIA;
    v->tx = t;
    return 0;
}

static int tx_meter(xvol_t *v, xbuf_t *b)
{
    xtx_t *t = v->tx;
    if (!t) return xfs_corrompido(v, "cambio fuera de una transacción", b->daddr);
    if (b->sujo || b->ordenado) return 0;
    if (t->n == t->cap) {
        uint32_t cap = t->cap ? t->cap * 2 : 32;
        xbuf_t **n = kmalloc(cap * sizeof *n);
        if (!n) return ERRO_SEM_MEMORIA;
        if (t->bufs) { memcpy(n, t->bufs, t->n * sizeof *n); kfree(t->bufs); }
        t->bufs = n;
        t->cap = cap;
    }
    t->bufs[t->n++] = b;
    xfs_buf_segurar(b);
    return 0;
}

int xfs_tx_sujar(xvol_t *v, xbuf_t *b, uint32_t ini, uint32_t fim)
{
    if (fim > b->tam) fim = b->tam;
    if (ini >= fim) return 0;
    if (b->ordenado) return 0;
    int r = tx_meter(v, b);
    if (r < 0) return r;
    if (!b->sujo) { b->sujo = true; b->suj_ini = ini; b->suj_fim = fim; }
    else {
        if (ini < b->suj_ini) b->suj_ini = ini;
        if (fim > b->suj_fim) b->suj_fim = fim;
    }
    return 0;
}

int xfs_tx_ordenado(xvol_t *v, xbuf_t *b)
{
    int r = tx_meter(v, b);
    if (r < 0) return r;
    b->ordenado = true;
    return 0;
}

static void tx_fim(xvol_t *v, bool descartar)
{
    xtx_t *t = v->tx;
    if (!t) return;
    for (uint32_t i = 0; i < t->n; i++) {
        xbuf_t *b = t->bufs[i];
        if (descartar) { b->valido = false; b->verificado = 0; }   /* se vuelve a leer del disco */
        b->sujo = b->ordenado = b->novo = false;
        xfs_buf_soltar(b);
    }
    if (t->bufs) kfree(t->bufs);
    kfree(t);
    v->tx = NULL;
    xfs_buf_esquecer_limpos(v);
}

void xfs_tx_abortar(xvol_t *v) { tx_fim(v, true); }

static uint16_t blft_de(const uint8_t *b)
{
    switch (be32(b)) {
    case AGF_MAGIA: return BLFT_AGF;
    case AGI_MAGIA: return BLFT_AGI;
    case AGFL_MAGIA: return BLFT_AGFL;
    case SB_MAGIA: return BLFT_SB;
    case AB3B_MAGIA: case AB3C_MAGIA: case IAB3_MAGIA: case FIB3_MAGIA: case BMA3_MAGIA: return BLFT_BTREE;
    case DIR_BLOCO_V5: return BLFT_DIR_BLOCO;
    case DIR_DADOS_V5: return BLFT_DIR_DADOS;
    case DIR_LIVRE_V5: return BLFT_DIR_LIVRE;
    case LIGACAO_MAGIA: return BLFT_SYMLINK;
    }
    switch (be16(b + 8)) {
    case FOLHA1_V5: return BLFT_DIR_FOLHA1;
    case FOLHAN_V5: return BLFT_DIR_FOLHAN;
    case NO_DA_V5: return BLFT_DA_NO;
    }
    if (be16(b) == INODE_MAGIA) return BLFT_DINO;
    return BLFT_DESCONHECIDO;
}

/* El flujo de operaciones de una transacción, partido en registros de CAB_CICLO bytes. */
typedef struct {
    xvol_t  *v;
    diario_t *g;
    uint8_t *rec;          /* datos del registro en curso */
    uint32_t n, nops;
    uint32_t tid;
    uint64_t cauda;        /* LSN del primer registro de la transacción */
    int      erro;
} fluxo_t;

static void fluxo_fechar(fluxo_t *f)
{
    if (!f->n || f->erro) return;
    uint64_t lsn;
    f->erro = registro_gravar(f->v, f->g, f->rec, f->n, f->nops, f->cauda, &lsn);
    if (!f->cauda) f->cauda = lsn;
    f->n = f->nops = 0;
}

static void fluxo_op(fluxo_t *f, uint8_t marcas, const uint8_t *d, uint32_t len)
{
    bool partida = false;
    do {
        if (f->erro) return;
        if (CAB_CICLO - f->n < 12 + (len ? 16 : 0)) fluxo_fechar(f);
        uint32_t cabe = CAB_CICLO - f->n - 12, k = len < cabe ? len : cabe;
        uint8_t m = marcas;
        if (partida) m = (uint8_t)((m & ~(OP_START | OP_CONT)) | OP_WAS_CONT | (k == len ? OP_END : OP_CONT));
        else if (k < len) m |= OP_CONT;
        uint8_t *o = f->rec + f->n;
        pbe32(o, f->tid);
        pbe32(o + 4, k);
        o[8] = CLI_TRANS;
        o[9] = m;
        o[10] = o[11] = 0;
        if (k) memcpy(o + 12, d, k);
        f->n += 12 + k;
        f->nops++;
        d += k;
        len -= k;
        partida = true;
    } while (len);
}

/* Registra en el flujo la parte [ini, fim) (relativa a la parte) de un búfer de "nbb" BB en "daddr". */
static void fluxo_buf(fluxo_t *f, uint64_t daddr, uint32_t nbb, uint16_t tipo, const uint8_t *dados, uint32_t ini, uint32_t fim)
{
    uint32_t c0 = ini / 128, c1 = (fim + 127) / 128, chunks = nbb * 4, palavras = (chunks + 31) / 32;
    uint8_t fmt[20 + 4 * 33];
    memset(fmt, 0, sizeof fmt);
    ple16(fmt, LI_BUF);
    ple16(fmt + 2, 2);
    ple16(fmt + 4, (uint32_t)tipo << 11);
    ple16(fmt + 6, nbb);
    ple64(fmt + 8, daddr);
    ple32(fmt + 16, palavras);
    for (uint32_t c = c0; c < c1; c++) fmt[20 + (c / 32) * 4 + (c % 32) / 8] |= (uint8_t)(1u << (c % 8));
    fluxo_op(f, 0, fmt, 20 + 4 * palavras);
    fluxo_op(f, 0, dados + c0 * 128, (c1 - c0) * 128);
}

int xfs_tx_confirmar(xvol_t *v)
{
    xtx_t *t = v->tx;
    if (!t) return 0;
    if (!t->n) { tx_fim(v, false); return 0; }
    if (!v->diario_ok || v->erro_grave) { tx_fim(v, true); return ERRO_ACESSO; }
    diario_t g;
    int r = diario_abrir(v, &g);
    if (r < 0) { tx_fim(v, true); return r; }
    uint64_t lsn = (uint64_t)v->log_ciclo << 32 | v->log_cab;
    /* LSN y sumas de cada metadato */
    uint32_t itens = t->nicr;
    for (uint32_t i = 0; i < t->n; i++) {
        xbuf_t *b = t->bufs[i];
        xfs_carimbar(v, b->dados, b->tam, lsn, b->ordenado ? 0 : b->suj_ini, b->ordenado ? b->tam : b->suj_fim);
        if (b->ordenado) continue;
        if (b->novo) { b->suj_ini = 0; b->suj_fim = b->tam; }
        if (be16(b->dados) == INODE_MAGIA) {   /* los inodos tocados enteros (con su LSN y su suma) */
            b->suj_ini -= b->suj_ini % v->isz;
            b->suj_fim = (b->suj_fim + v->isz - 1) / v->isz * v->isz;
        } else if (b->tam <= v->sectsize || blft_de(b->dados) != BLFT_DESCONHECIDO) {
            /* la cabecera con el LSN y la suma también ha cambiado */
            if (b->suj_ini > 0) b->suj_ini = 0;
            if (blft_de(b->dados) == BLFT_AGF || blft_de(b->dados) == BLFT_AGI || blft_de(b->dados) == BLFT_AGFL ||
                blft_de(b->dados) == BLFT_SB) b->suj_fim = b->tam;
        }
        itens += b->npartes ? b->npartes : 1;
    }
    fluxo_t f;
    memset(&f, 0, sizeof f);
    f.v = v;
    f.g = &g;
    f.tid = 0x53470000u | (++v->geracao & 0xFFFF);
    f.rec = kmalloc(CAB_CICLO);
    if (!f.rec) { diario_fechar(&g); tx_fim(v, true); return ERRO_SEM_MEMORIA; }
    fluxo_op(&f, OP_START, NULL, 0);
    uint8_t th[16];
    ple32(th, TRAN_MAGIA);
    ple32(th + 4, 40);              /* tipo: «checkpoint», como una transacción cualquiera */
    ple32(th + 8, f.tid);
    ple32(th + 12, itens);
    fluxo_op(&f, 0, th, 16);
    for (uint32_t i = 0; i < t->n; i++) {
        xbuf_t *b = t->bufs[i];
        if (b->ordenado) continue;
        uint16_t tipo = blft_de(b->dados);
        if (!b->npartes) fluxo_buf(&f, b->daddr, b->tam / 512, tipo, b->dados, b->suj_ini, b->suj_fim);
        else
            for (uint32_t p = 0; p < b->npartes; p++) {
                uint32_t a = p * b->tam_parte, z = a + b->tam_parte;
                uint32_t ini = b->suj_ini > a ? b->suj_ini : a, fim = b->suj_fim < z ? b->suj_fim : z;
                if (ini >= fim) { ini = a; fim = a + 128; }   /* cada parte lleva al menos su primer trozo */
                fluxo_buf(&f, b->partes[p], b->tam_parte / 512, tipo, b->dados + a, ini - a, fim - a);
            }
    }
    for (uint32_t i = 0; i < t->nicr; i++) {
        uint8_t ic[28];
        ple16(ic, LI_ICREATE);
        ple16(ic + 2, 1);
        pbe32(ic + 4, t->icr[i].ag);
        pbe32(ic + 8, t->icr[i].agbno);
        pbe32(ic + 12, t->icr[i].count);
        pbe32(ic + 16, v->isz);
        pbe32(ic + 20, t->icr[i].len);
        pbe32(ic + 24, t->icr[i].gen);
        fluxo_op(&f, 0, ic, 28);
    }
    fluxo_op(&f, OP_COMMIT, NULL, 0);
    fluxo_fechar(&f);
    kfree(f.rec);
    r = f.erro;
    if (r == 0 && disco_sincronizar(v->d) < 0) r = ERRO_ACESSO;
    if (r < 0) {
        /* el registro puede haber quedado a medias: no vale; nada está en su sitio todavía */
        klog("[XFS] %s: no se pudo escribir el diario (%d): el volumen deja de escribirse\n", v->d->nome, r);
        v->erro_grave = true;
        diario_fechar(&g);
        tx_fim(v, true);
        return r;
    }
    /* ya está en el diario: ahora cada búfer en su sitio */
    for (uint32_t i = 0; i < t->n && r == 0; i++) {
        xbuf_t *b = t->bufs[i];
        if (!b->npartes) r = xfs_gravar_setores(v, b->daddr, b->tam / 512, b->dados);
        else
            for (uint32_t p = 0; p < b->npartes && r == 0; p++)
                r = xfs_gravar_setores(v, b->partes[p], b->tam_parte / 512, b->dados + p * b->tam_parte);
    }
    if (r == 0 && disco_sincronizar(v->d) < 0) r = ERRO_ACESSO;
    diario_fechar(&g);
    if (r < 0) {
        /* el diario lo tiene: al volver a montar se reproduce */
        klog("[XFS] %s: error al grabar los metadatos (%d): el volumen deja de escribirse\n", v->d->nome, r);
        v->erro_grave = true;
        tx_fim(v, true);
        return r;
    }
    v->fdblocks += t->d_fdblocks;
    v->icount += t->d_icount;
    v->ifree += t->d_ifree;
    tx_fim(v, false);
    return 0;
}
