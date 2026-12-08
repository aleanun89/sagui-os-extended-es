// SPDX-License-Identifier: GPL-3.0-only
/* xfs_escrita.c - escritura en XFS (D623, fase 2b de docs/xfs.md).
 *
 * Implementación propia, escrita desde cero con la especificación pública «XFS Algorithms &
 * Data Structures» (formatos del disco); no se copió ni se tradujo código de Linux ni de
 * xfsprogs (GPL-2.0-only). Cada imagen que escribe la prueba h621 se comprueba con xfs_repair -n
 * y se vuelve a leer con el XFS de Linux.
 *
 * Solo en volúmenes v5 sin reflink, rmapbt, cuotas ni volumen de tiempo real (xfs.c lo decide).
 * Cada operación del VFS es una transacción (xfs_diario.c): los metadatos cambian en búferes
 * retenidos y al final se escriben en el diario, luego en su sitio. Los datos de los ficheros no
 * van al diario: se escriben en bloques recién asignados antes de confirmar la transacción que los
 * enlaza (si se corta antes, siguen libres) o encima de los suyos.
 *
 * Partes:
 *   - árboles B+ cortos (bnobt, cntbt, inobt, finobt): búsqueda con camino, insertar con división
 *     de bloques (y raíz nueva), borrar (un bloque vacío se libera), claves de los padres;
 *   - espacio libre: la AGFL (lista de bloques para los árboles de libres), quitar y devolver
 *     tramos con fusión de vecinos, asignar cerca de un bloque o el mejor por tamaño;
 *   - inodos: trozos de 64 (alineados, con icreate en el diario), inobt y finobt;
 *   - mapa de un fichero: la lista de extents en memoria; si no cabe en el inodo, el bmbt se
 *     reconstruye entero (en los mismos bloques mientras se pueda);
 *   - carpetas: shortform y block se rehacen enteras; leaf y node se cambian por entradas, con
 *     división de hojas y nodos del da-btree y bloques de índice de libres;
 *   - las operaciones del VFS. */
#include "xfs_int.h"
#include "permisos.h"

uint32_t hora_utc(void);   /* relogio.h (no se incluye: arrastra cabeceras del userland) */

#define NULO_AGB      0xFFFFFFFFu
#define SBT_CAB       56            /* cabecera de un bloque de árbol corto (v5) */
#define BMBT_CAB      72            /* cabecera de un bloque del bmbt (v5) */
#define INOS_TROZO    64            /* inodos por trozo */
#define EXT_MAX       0x1FFFFFu     /* bloques por registro de extent (21 bits) */

static uint32_t agora(void) { return hora_utc(); }

/* ------------------------------------------------------------ cabeceras de grupo */

#define CAB_AGF  1
#define CAB_AGI  2
#define CAB_AGFL 3

static int ag_cab(xvol_t *v, uint32_t ag, int qual, xbuf_t **saida)
{
    uint64_t s = xfs_fsb_setor(v, (uint64_t)ag << v->agblklog) + (uint64_t)qual * (v->sectsize / 512);
    xbuf_t *b;
    int r = xfs_buf_ler(v, s, v->sectsize, &b);
    if (r < 0) return r;
    static const uint32_t magia[4] = { 0, AGF_MAGIA, AGI_MAGIA, AGFL_MAGIA };
    static const uint32_t soma[4] = { 0, 216, 312, 32 };
    if (b->verificado != magia[qual]) {
        const uint8_t *p = b->dados;
        bool ok = be32(p) == magia[qual] && be32(p + (qual == CAB_AGFL ? 4 : 8)) == ag;
        if (ok && !xfs_soma_ok(v, p, v->sectsize, soma[qual], "cabecera de grupo", ag)) ok = false;
        if (!ok) { xfs_buf_soltar(b); return xfs_corrompido(v, "cabecera de grupo", ag); }
        b->verificado = magia[qual];
    }
    *saida = b;
    return 0;
}

static uint32_t agfl_tam(xvol_t *v) { return (v->sectsize - 36) / 4; }

static uint64_t fsb_de(xvol_t *v, uint32_t ag, uint32_t agbno) { return (uint64_t)ag << v->agblklog | agbno; }
static uint32_t ag_de(xvol_t *v, uint64_t fsb) { return (uint32_t)(fsb >> v->agblklog); }
static uint32_t agbno_de(xvol_t *v, uint64_t fsb) { return (uint32_t)(fsb & ((1ull << v->agblklog) - 1)); }
static uint32_t ag_tam(xvol_t *v, uint32_t ag)
{
    uint64_t resto = v->dblocks - (uint64_t)ag * v->agblocks;
    return resto < v->agblocks ? (uint32_t)resto : v->agblocks;
}

/* ------------------------------------------------------------ árboles B+ cortos */

typedef struct sbt_tipo {
    const char *nome;
    uint32_t magia;
    uint32_t reclen, keylen;
    int      cab;              /* CAB_AGF o CAB_AGI: donde están la raíz y el nivel */
    uint32_t off_raiz, off_nivel;
    uint32_t off_blocos;       /* contador de bloques en la cabecera (0 = el de la AGF, btreeblks) */
    int    (*cmp)(const uint8_t *a, const uint8_t *b);
} sbt_tipo_t;

static int cmp32(uint32_t a, uint32_t b) { return a < b ? -1 : a > b; }
static int cmp_bno(const uint8_t *a, const uint8_t *b) { return cmp32(be32(a), be32(b)); }
static int cmp_cnt(const uint8_t *a, const uint8_t *b)
{
    int c = cmp32(be32(a + 4), be32(b + 4));
    return c ? c : cmp32(be32(a), be32(b));
}
static int cmp_ino(const uint8_t *a, const uint8_t *b) { return cmp32(be32(a), be32(b)); }

static const sbt_tipo_t T_BNO  = { "bnobt",  AB3B_MAGIA, 8,  8, CAB_AGF, 16, 28, 0,   cmp_bno };
static const sbt_tipo_t T_CNT  = { "cntbt",  AB3C_MAGIA, 8,  8, CAB_AGF, 20, 32, 0,   cmp_cnt };
static const sbt_tipo_t T_INO  = { "inobt",  IAB3_MAGIA, 16, 4, CAB_AGI, 20, 24, 336, cmp_ino };
static const sbt_tipo_t T_FINO = { "finobt", FIB3_MAGIA, 16, 4, CAB_AGI, 328, 332, 340, cmp_ino };

typedef struct {
    xvol_t   *v;
    const sbt_tipo_t *t;
    uint32_t  ag;
    xbuf_t   *cab;
    uint32_t  niveis;
    xbuf_t   *b[ALTURA_MAX];
    int       i[ALTURA_MAX];
} sbc_t;

static uint32_t sb_nrec(const xbuf_t *b) { return be16(b->dados + 6); }
static uint32_t sbt_max(sbc_t *c, uint32_t nivel)
{
    return nivel ? (c->v->bs - SBT_CAB) / (c->t->keylen + 4) : (c->v->bs - SBT_CAB) / c->t->reclen;
}
static uint8_t *sb_rec(sbc_t *c, xbuf_t *b, uint32_t i) { return b->dados + SBT_CAB + i * c->t->reclen; }
static uint8_t *sb_chave(sbc_t *c, xbuf_t *b, uint32_t i) { return b->dados + SBT_CAB + i * c->t->keylen; }
static uint8_t *sb_ptr(sbc_t *c, xbuf_t *b, uint32_t i)
{
    return b->dados + SBT_CAB + sbt_max(c, 1) * c->t->keylen + i * 4;
}
static uint32_t sb_agbno(sbc_t *c, xbuf_t *b) { return agbno_de(c->v, (b->daddr << 9) >> c->v->blocklog); }

static int sbc_ler(sbc_t *c, uint32_t agbno, uint32_t nivel, xbuf_t **saida)
{
    xvol_t *v = c->v;
    if (agbno >= ag_tam(v, c->ag)) return xfs_corrompido(v, c->t->nome, agbno);
    uint64_t daddr = xfs_fsb_setor(v, fsb_de(v, c->ag, agbno));
    xbuf_t *b;
    int r = xfs_buf_ler(v, daddr, v->bs, &b);
    if (r < 0) return r;
    const uint8_t *p = b->dados;
    if (b->verificado != c->t->magia) {
        bool ok = be32(p) == c->t->magia && xfs_soma_ok(v, p, v->bs, 52, c->t->nome, agbno) &&
                  be64(p + 16) == daddr && be32(p + 48) == c->ag && memcmp(p + 32, v->uuid, 16) == 0;
        if (!ok) { xfs_buf_soltar(b); return xfs_corrompido(v, c->t->nome, agbno); }
        b->verificado = c->t->magia;
    }
    if (be16(p + 4) != nivel || be16(p + 6) > sbt_max(c, nivel)) { xfs_buf_soltar(b); return xfs_corrompido(v, c->t->nome, agbno); }
    *saida = b;
    return 0;
}

static void sbc_soltar(sbc_t *c)
{
    for (uint32_t l = 0; l < ALTURA_MAX; l++) { xfs_buf_soltar(c->b[l]); c->b[l] = NULL; }
    xfs_buf_soltar(c->cab);
    c->cab = NULL;
}

static int sbc_abrir(sbc_t *c, xvol_t *v, const sbt_tipo_t *t, uint32_t ag)
{
    memset(c, 0, sizeof *c);
    c->v = v;
    c->t = t;
    c->ag = ag;
    int r = ag_cab(v, ag, t->cab, &c->cab);
    if (r < 0) return r;
    c->niveis = be32(c->cab->dados + t->off_nivel);
    if (!c->niveis || c->niveis > ALTURA_MAX) { sbc_soltar(c); return xfs_corrompido(v, t->nome, c->niveis); }
    return 0;
}

/* Baja hasta la hoja: en cada nivel, el último hijo con clave <= "chave"; en la hoja, el último
 * registro <= "chave" (-1 si no hay ninguno). */
static int sbc_ir(sbc_t *c, const uint8_t *chave)
{
    for (uint32_t l = 0; l < ALTURA_MAX; l++) { xfs_buf_soltar(c->b[l]); c->b[l] = NULL; }
    uint32_t agbno = be32(c->cab->dados + c->t->off_raiz);
    for (int l = (int)c->niveis - 1; l >= 0; l--) {
        int r = sbc_ler(c, agbno, (uint32_t)l, &c->b[l]);
        if (r < 0) return r;
        xbuf_t *b = c->b[l];
        int n = (int)sb_nrec(b), lo = 0, hi = n;
        while (lo < hi) {   /* el primero con clave > chave */
            int m = (lo + hi) / 2;
            const uint8_t *k = l ? sb_chave(c, b, (uint32_t)m) : sb_rec(c, b, (uint32_t)m);
            if (c->t->cmp(k, chave) <= 0) lo = m + 1; else hi = m;
        }
        c->i[l] = lo - 1;
        if (l) {
            if (!n) return xfs_corrompido(c->v, c->t->nome, agbno);
            if (c->i[l] < 0) c->i[l] = 0;
            agbno = be32(sb_ptr(c, b, (uint32_t)c->i[l]));
        }
    }
    return 0;
}

/* Al registro siguiente (1) o al final (0). */
static int sbc_prox(sbc_t *c)
{
    c->i[0]++;
    if (c->i[0] < (int)sb_nrec(c->b[0])) return 1;
    uint32_t l = 1;
    while (l < c->niveis && c->i[l] + 1 >= (int)sb_nrec(c->b[l])) l++;
    if (l >= c->niveis) return 0;
    c->i[l]++;
    for (; l > 0; l--) {
        uint32_t agbno = be32(sb_ptr(c, c->b[l], (uint32_t)c->i[l]));
        xfs_buf_soltar(c->b[l - 1]);
        c->b[l - 1] = NULL;
        int r = sbc_ler(c, agbno, l - 1, &c->b[l - 1]);
        if (r < 0) return r;
        c->i[l - 1] = 0;
    }
    return sb_nrec(c->b[0]) ? 1 : 0;
}

/* Al registro anterior (1) o antes del principio (0). */
static uint8_t *sbc_reg(sbc_t *c) { return sb_rec(c, c->b[0], (uint32_t)c->i[0]); }

static int sujar_todo(xvol_t *v, xbuf_t *b) { return xfs_tx_sujar(v, b, 0, b->tam); }

/* Tras cambiar la primera entrada del nivel "l", las claves de los padres. */
static int sbc_chaves(sbc_t *c, uint32_t l)
{
    for (; l + 1 < c->niveis; l++) {
        xbuf_t *f = c->b[l], *p = c->b[l + 1];
        if (!sb_nrec(f)) break;
        const uint8_t *k = l ? sb_chave(c, f, 0) : sb_rec(c, f, 0);
        uint8_t *dst = sb_chave(c, p, (uint32_t)c->i[l + 1]);
        if (!memcmp(dst, k, c->t->keylen)) break;
        memcpy(dst, k, c->t->keylen);
        int r = sujar_todo(c->v, p);
        if (r < 0) return r;
        if (c->i[l + 1] != 0) break;
    }
    return 0;
}

static int sbc_atualizar(sbc_t *c, const uint8_t *rec)
{
    memcpy(sbc_reg(c), rec, c->t->reclen);
    int r = sujar_todo(c->v, c->b[0]);
    if (r == 0 && c->i[0] == 0) r = sbc_chaves(c, 0);
    return r;
}

static int livre_tirar(xvol_t *v, uint32_t ag, uint32_t agbno, uint32_t len);
static int livre_por(xvol_t *v, uint32_t ag, uint32_t agbno, uint32_t len);
static int fl_obter(xvol_t *v, uint32_t ag, uint32_t *agbno);
static int fl_por(xvol_t *v, uint32_t ag, uint32_t agbno);
static int fl_ajustar(xvol_t *v, uint32_t ag);
static int alocar_ag(xvol_t *v, uint32_t ag, uint32_t alvo, uint32_t min, uint32_t max, uint32_t alinh,
                     uint32_t *agbno, uint32_t *len);

/* Un bloque para el árbol: los de libres salen de la AGFL; los de inodos, del espacio libre. */
static int sbt_bloco_novo(sbc_t *c, uint32_t nivel, xbuf_t **saida)
{
    xvol_t *v = c->v;
    uint32_t agbno, n;
    int r;
    if (c->t->cab == CAB_AGF) r = fl_obter(v, c->ag, &agbno);
    else r = alocar_ag(v, c->ag, sb_agbno(c, c->b[0] ? c->b[0] : c->cab), 1, 1, 1, &agbno, &n);
    if (r < 0) return r;
    uint64_t daddr = xfs_fsb_setor(v, fsb_de(v, c->ag, agbno));
    r = xfs_buf_novo(v, daddr, v->bs, saida);
    if (r < 0) return r;
    uint8_t *p = (*saida)->dados;
    pbe32(p, c->t->magia);
    pbe16(p + 4, nivel);
    pbe16(p + 6, 0);
    pbe32(p + 8, NULO_AGB);
    pbe32(p + 12, NULO_AGB);
    pbe64(p + 16, daddr);
    memcpy(p + 32, v->uuid, 16);
    pbe32(p + 48, c->ag);
    (*saida)->verificado = c->t->magia;
    r = sujar_todo(v, *saida);
    if (r < 0) return r;
    /* contadores de bloques: btreeblks (AGF) o iblocks/fblocks (AGI, con inobtcount) */
    if (c->t->cab == CAB_AGF) {
        pbe32(c->cab->dados + 60, be32(c->cab->dados + 60) + 1);
        return sujar_todo(v, c->cab);
    }
    if (v->ro_compat & RO_INOBTCNT) {
        pbe32(c->cab->dados + c->t->off_blocos, be32(c->cab->dados + c->t->off_blocos) + 1);
        return sujar_todo(v, c->cab);
    }
    return 0;
}

static int sbt_bloco_liberar(sbc_t *c, uint32_t agbno)
{
    xvol_t *v = c->v;
    int r;
    if (c->t->cab == CAB_AGF) {
        r = fl_por(v, c->ag, agbno);
        if (r == 0) { pbe32(c->cab->dados + 60, be32(c->cab->dados + 60) - 1); r = sujar_todo(v, c->cab); }
    } else {
        r = fl_ajustar(v, c->ag);   /* fuera de los árboles de libres: se puede ajustar la AGFL aquí */
        if (r == 0) r = livre_por(v, c->ag, agbno, 1);
        if (r == 0 && (v->ro_compat & RO_INOBTCNT)) {
            pbe32(c->cab->dados + c->t->off_blocos, be32(c->cab->dados + c->t->off_blocos) - 1);
            r = sujar_todo(v, c->cab);
        }
    }
    return r;
}

/* Inserta en el nivel "l", en la posición "p", la entrada "e" (registro en la hoja, clave en un
 * nodo, con el puntero "ptr"). Divide el bloque si no cabe. El cursor no vale después. */
static int sbc_inserir_nivel(sbc_t *c, uint32_t l, uint32_t p, const uint8_t *e, uint32_t ptr)
{
    xvol_t *v = c->v;
    xbuf_t *b = c->b[l];
    uint32_t n = sb_nrec(b), max = sbt_max(c, l), tam = l ? c->t->keylen : c->t->reclen;
    int r;
    if (n < max) {
        uint8_t *base = l ? sb_chave(c, b, 0) : sb_rec(c, b, 0);
        memmove(base + (p + 1) * tam, base + p * tam, (n - p) * tam);
        memcpy(base + p * tam, e, tam);
        if (l) {
            uint8_t *pp = sb_ptr(c, b, 0);
            memmove(pp + (p + 1) * 4, pp + p * 4, (n - p) * 4);
            pbe32(pp + p * 4, ptr);
        }
        pbe16(b->dados + 6, n + 1);
        r = sujar_todo(v, b);
        if (r == 0 && p == 0) { c->i[l] = 0; r = sbc_chaves(c, l); }
        return r;
    }
    /* dividir: la mitad de arriba a un bloque nuevo, a la derecha */
    xbuf_t *nb;
    r = sbt_bloco_novo(c, l, &nb);
    if (r < 0) return r;
    uint32_t nbno = sb_agbno(c, nb), bno = sb_agbno(c, b), dir = be32(b->dados + 12);
    uint32_t k = n / 2, m = n - k;
    uint8_t *src = l ? sb_chave(c, b, k) : sb_rec(c, b, k), *dst = l ? sb_chave(c, nb, 0) : sb_rec(c, nb, 0);
    memcpy(dst, src, m * tam);
    if (l) memcpy(sb_ptr(c, nb, 0), sb_ptr(c, b, k), m * 4);
    pbe16(nb->dados + 6, m);
    pbe16(b->dados + 6, k);
    pbe32(nb->dados + 8, bno);
    pbe32(nb->dados + 12, dir);
    pbe32(b->dados + 12, nbno);
    if (dir != NULO_AGB) {
        xbuf_t *d;
        r = sbc_ler(c, dir, l, &d);
        if (r < 0) { xfs_buf_soltar(nb); return r; }
        pbe32(d->dados + 8, nbno);
        r = sujar_todo(v, d);
        xfs_buf_soltar(d);
        if (r < 0) { xfs_buf_soltar(nb); return r; }
    }
    r = sujar_todo(v, b);
    if (r == 0) r = sujar_todo(v, nb);
    if (r < 0) { xfs_buf_soltar(nb); return r; }
    /* la entrada nueva, en la mitad que le toca (las dos tienen sitio) */
    xbuf_t *alvo = p <= k ? b : nb;
    uint32_t q = p <= k ? p : p - k, na = sb_nrec(alvo);
    uint8_t *base = l ? sb_chave(c, alvo, 0) : sb_rec(c, alvo, 0);
    memmove(base + (q + 1) * tam, base + q * tam, (na - q) * tam);
    memcpy(base + q * tam, e, tam);
    if (l) {
        uint8_t *pp = sb_ptr(c, alvo, 0);
        memmove(pp + (q + 1) * 4, pp + q * 4, (na - q) * 4);
        pbe32(pp + q * 4, ptr);
    }
    pbe16(alvo->dados + 6, na + 1);
    uint8_t chave_nb[16];
    memcpy(chave_nb, l ? sb_chave(c, nb, 0) : sb_rec(c, nb, 0), c->t->keylen);
    if (l + 1 >= c->niveis) {
        /* era la raíz: una raíz nueva con los dos */
        xbuf_t *rb;
        r = sbt_bloco_novo(c, l + 1, &rb);
        if (r < 0) { xfs_buf_soltar(nb); return r; }
        memcpy(sb_chave(c, rb, 0), l ? sb_chave(c, b, 0) : sb_rec(c, b, 0), c->t->keylen);
        memcpy(sb_chave(c, rb, 1), chave_nb, c->t->keylen);
        pbe32(sb_ptr(c, rb, 0), bno);
        pbe32(sb_ptr(c, rb, 1), nbno);
        pbe16(rb->dados + 6, 2);
        pbe32(c->cab->dados + c->t->off_raiz, sb_agbno(c, rb));
        pbe32(c->cab->dados + c->t->off_nivel, c->niveis + 1);
        c->niveis++;
        xfs_buf_soltar(rb);
        xfs_buf_soltar(nb);
        return sujar_todo(v, c->cab);
    }
    xfs_buf_soltar(nb);
    if (p == 0) { c->i[l] = 0; r = sbc_chaves(c, l); if (r < 0) return r; }
    return sbc_inserir_nivel(c, l + 1, (uint32_t)c->i[l + 1] + 1, chave_nb, nbno);
}

/* Inserta un registro (el cursor apunta al último <= él, tras sbc_ir). */
static int sbc_inserir(sbc_t *c, const uint8_t *rec)
{
    return sbc_inserir_nivel(c, 0, (uint32_t)(c->i[0] + 1), rec, 0);
}

/* Ajusta los punteros a hermanos del bloque "bno" del nivel "l" (lado: 8 = izquierdo, 12 = derecho). */
static int sbc_irmao_fixar(sbc_t *c, uint32_t l, uint32_t bno, uint32_t lado, uint32_t valor)
{
    if (bno == NULO_AGB) return 0;
    xbuf_t *x;
    int r = sbc_ler(c, bno, l, &x);
    if (r < 0) return r;
    pbe32(x->dados + lado, valor);
    r = sujar_todo(c->v, x);
    xfs_buf_soltar(x);
    return r;
}

/* Borra la entrada "p" del nivel "l". Un bloque que no es la raíz y se queda con menos de la
 * mitad toma una entrada de un hermano (del mismo padre) o se junta con él; una raíz con un
 * solo hijo deja su sitio a ese hijo. El cursor no vale después. */
static int sbc_apagar_nivel(sbc_t *c, uint32_t l, uint32_t p)
{
    xvol_t *v = c->v;
    xbuf_t *b = c->b[l];
    uint32_t n = sb_nrec(b), tam = l ? c->t->keylen : c->t->reclen;
    if (p >= n) return xfs_corrompido(v, c->t->nome, p);
    uint8_t *base = l ? sb_chave(c, b, 0) : sb_rec(c, b, 0);
    memmove(base + p * tam, base + (p + 1) * tam, (n - p - 1) * tam);
    if (l) { uint8_t *pp = sb_ptr(c, b, 0); memmove(pp + p * 4, pp + (p + 1) * 4, (n - p - 1) * 4); }
    uint32_t n1 = n - 1;
    pbe16(b->dados + 6, n1);
    int r = sujar_todo(v, b);
    if (r < 0) return r;
    if (l + 1 >= c->niveis) {   /* la raíz */
        if (l > 0 && n1 == 1) {
            uint32_t filho = be32(sb_ptr(c, b, 0)), bno = sb_agbno(c, b);
            pbe32(c->cab->dados + c->t->off_raiz, filho);
            pbe32(c->cab->dados + c->t->off_nivel, c->niveis - 1);
            c->niveis--;
            r = sujar_todo(v, c->cab);
            xfs_buf_soltar(c->b[l]);
            c->b[l] = NULL;
            if (r == 0) r = sbt_bloco_liberar(c, bno);
            return r;
        }
        if (l > 0 && n1 == 0) return xfs_corrompido(v, c->t->nome, sb_agbno(c, b));
        return 0;
    }
    uint32_t min = sbt_max(c, l) / 2;
    if (n1 >= min) {
        if (p == 0) { c->i[l] = 0; r = sbc_chaves(c, l); }
        return r;
    }
    xbuf_t *pai = c->b[l + 1];
    uint32_t ip = (uint32_t)c->i[l + 1], np = sb_nrec(pai);
    if (np < 2) return xfs_corrompido(v, c->t->nome, sb_agbno(c, pai));
    bool esq = ip > 0;
    uint32_t sbno = be32(sb_ptr(c, pai, esq ? ip - 1 : ip + 1)), bno = sb_agbno(c, b);
    xbuf_t *s;
    r = sbc_ler(c, sbno, l, &s);
    if (r < 0) return r;
    uint32_t ns = sb_nrec(s);
    uint8_t *bs = l ? sb_chave(c, s, 0) : sb_rec(c, s, 0);
    if (ns > min) {   /* tomar una entrada del hermano */
        if (esq) {
            memmove(base + tam, base, n1 * tam);
            memcpy(base, bs + (ns - 1) * tam, tam);
            if (l) {
                uint8_t *pp = sb_ptr(c, b, 0);
                memmove(pp + 4, pp, n1 * 4);
                memcpy(pp, sb_ptr(c, s, ns - 1), 4);
            }
            memcpy(sb_chave(c, pai, ip), base, c->t->keylen);   /* ip > 0: no sube más */
        } else {
            memcpy(base + n1 * tam, bs, tam);
            if (l) memcpy(sb_ptr(c, b, n1), sb_ptr(c, s, 0), 4);
            memmove(bs, bs + tam, (ns - 1) * tam);
            if (l) { uint8_t *pp = sb_ptr(c, s, 0); memmove(pp, pp + 4, (ns - 1) * 4); }
            memcpy(sb_chave(c, pai, ip + 1), bs, c->t->keylen);
        }
        pbe16(b->dados + 6, n1 + 1);
        pbe16(s->dados + 6, ns - 1);
        r = sujar_todo(v, s);
        xfs_buf_soltar(s);
        if (r == 0) r = sujar_todo(v, b);
        if (r == 0) r = sujar_todo(v, pai);
        if (r == 0 && !esq) { c->i[l] = 0; r = sbc_chaves(c, l); }   /* su primera clave pudo cambiar */
        return r;
    }
    /* juntar: el de la derecha pasa al de la izquierda y se libera */
    xbuf_t *E = esq ? s : b, *D = esq ? b : s;
    uint32_t ne = sb_nrec(E), nd = sb_nrec(D), dbno = sb_agbno(c, D), ebno = sb_agbno(c, E);
    uint8_t *be_ = l ? sb_chave(c, E, 0) : sb_rec(c, E, 0), *bd = l ? sb_chave(c, D, 0) : sb_rec(c, D, 0);
    memcpy(be_ + ne * tam, bd, nd * tam);
    if (l) memcpy(sb_ptr(c, E, ne), sb_ptr(c, D, 0), nd * 4);
    pbe16(E->dados + 6, ne + nd);
    uint32_t ddir = be32(D->dados + 12);
    pbe32(E->dados + 12, ddir);
    r = sujar_todo(v, E);
    if (r == 0 && !esq) { c->i[l] = 0; r = sbc_chaves(c, l); }   /* E es b: su primera clave pudo cambiar */
    xfs_buf_soltar(s);
    xfs_buf_soltar(c->b[l]);
    c->b[l] = NULL;
    (void)bno;
    if (r == 0) r = sbc_irmao_fixar(c, l, ddir, 8, ebno);
    if (r == 0) r = sbt_bloco_liberar(c, dbno);
    if (r < 0) return r;
    return sbc_apagar_nivel(c, l + 1, esq ? ip : ip + 1);
}

static int sbc_apagar(sbc_t *c) { return sbc_apagar_nivel(c, 0, (uint32_t)c->i[0]); }

/* ------------------------------------------------------------ espacio libre */

static void esquecer_bloco(xvol_t *v, uint64_t daddr, uint64_t n);

static void rec_livre(uint8_t *r, uint32_t s, uint32_t n) { pbe32(r, s); pbe32(r + 4, n); }

/* Busca exactamente el registro "rec" en el árbol y lo borra. */
static int sbt_apagar_exato(xvol_t *v, const sbt_tipo_t *t, uint32_t ag, const uint8_t *rec)
{
    sbc_t c;
    int r = sbc_abrir(&c, v, t, ag);
    if (r < 0) return r;
    r = sbc_ir(&c, rec);
    if (r == 0 && (c.i[0] < 0 || memcmp(sbc_reg(&c), rec, t->reclen))) r = xfs_corrompido(v, t->nome, be32(rec));
    if (r == 0) r = sbc_apagar(&c);
    sbc_soltar(&c);
    return r;
}

static int sbt_inserir(xvol_t *v, const sbt_tipo_t *t, uint32_t ag, const uint8_t *rec)
{
    sbc_t c;
    int r = sbc_abrir(&c, v, t, ag);
    if (r < 0) return r;
    r = sbc_ir(&c, rec);
    if (r == 0 && c.i[0] >= 0 && !t->cmp(sbc_reg(&c), rec)) r = xfs_corrompido(v, t->nome, be32(rec));
    if (r == 0) r = sbc_inserir(&c, rec);
    sbc_soltar(&c);
    return r;
}

/* agf_longest: el tramo libre más largo (el último del cntbt). */
static int agf_longest(xvol_t *v, uint32_t ag)
{
    sbc_t c;
    int r = sbc_abrir(&c, v, &T_CNT, ag);
    if (r < 0) return r;
    uint8_t k[8];
    rec_livre(k, NULO_AGB, NULO_AGB);
    r = sbc_ir(&c, k);
    uint32_t longo = 0;
    if (r == 0 && c.i[0] >= 0) longo = be32(sbc_reg(&c) + 4);
    if (r == 0 && be32(c.cab->dados + 56) != longo) { pbe32(c.cab->dados + 56, longo); r = sujar_todo(v, c.cab); }
    sbc_soltar(&c);
    return r;
}

static int agf_somar_livres(xvol_t *v, uint32_t ag, int32_t d)
{
    xbuf_t *agf;
    int r = ag_cab(v, ag, CAB_AGF, &agf);
    if (r < 0) return r;
    pbe32(agf->dados + 52, (uint32_t)((int32_t)be32(agf->dados + 52) + d));
    r = sujar_todo(v, agf);
    xfs_buf_soltar(agf);
    if (v->tx) v->tx->d_fdblocks += d;
    return r;
}

/* Quita [agbno, agbno + len) del espacio libre (tiene que estar dentro de un solo tramo libre). */
static int livre_tirar(xvol_t *v, uint32_t ag, uint32_t agbno, uint32_t len)
{
    sbc_t c;
    int r = sbc_abrir(&c, v, &T_BNO, ag);
    if (r < 0) return r;
    uint8_t k[8];
    rec_livre(k, agbno, 0);
    r = sbc_ir(&c, k);
    uint32_t s = 0, n = 0;
    if (r == 0) {
        if (c.i[0] < 0) r = xfs_corrompido(v, "bnobt (tramo libre que no está)", agbno);
        else {
            s = be32(sbc_reg(&c));
            n = be32(sbc_reg(&c) + 4);
            if (agbno < s || (uint64_t)agbno + len > (uint64_t)s + n) r = xfs_corrompido(v, "bnobt (tramo libre que no está)", agbno);
        }
    }
    if (r == 0) r = sbc_apagar(&c);
    sbc_soltar(&c);
    if (r < 0) return r;
    rec_livre(k, s, n);
    r = sbt_apagar_exato(v, &T_CNT, ag, k);
    if (r == 0 && agbno > s) {
        rec_livre(k, s, agbno - s);
        r = sbt_inserir(v, &T_BNO, ag, k);
        if (r == 0) r = sbt_inserir(v, &T_CNT, ag, k);
    }
    if (r == 0 && agbno + len < s + n) {
        rec_livre(k, agbno + len, s + n - agbno - len);
        r = sbt_inserir(v, &T_BNO, ag, k);
        if (r == 0) r = sbt_inserir(v, &T_CNT, ag, k);
    }
    if (r == 0) r = agf_somar_livres(v, ag, -(int32_t)len);
    if (r == 0) r = agf_longest(v, ag);
    return r;
}

/* Devuelve [agbno, agbno + len) al espacio libre, junto con los tramos vecinos. */
static int livre_por(xvol_t *v, uint32_t ag, uint32_t agbno, uint32_t len)
{
    if (!len || agbno >= ag_tam(v, ag) || len > ag_tam(v, ag) - agbno) return xfs_corrompido(v, "tramo a liberar", agbno);
    sbc_t c;
    int r = sbc_abrir(&c, v, &T_BNO, ag);
    if (r < 0) return r;
    uint8_t k[8];
    rec_livre(k, agbno, 0);
    r = sbc_ir(&c, k);
    uint32_t es = 0, en = 0, ds = 0, dn = 0;
    if (r == 0 && c.i[0] >= 0) {
        es = be32(sbc_reg(&c));
        en = be32(sbc_reg(&c) + 4);
        if ((uint64_t)es + en > agbno) r = xfs_corrompido(v, "bloque liberado dos veces", agbno);
        else if (es + en != agbno) en = 0;
    }
    if (r == 0) {
        int k2 = sbc_prox(&c);
        if (k2 < 0) r = k2;
        else if (k2 == 1) {
            ds = be32(sbc_reg(&c));
            dn = be32(sbc_reg(&c) + 4);
            if (ds < agbno + len) r = xfs_corrompido(v, "bloque liberado dos veces", agbno);
            else if (ds != agbno + len) dn = 0;
        }
    }
    sbc_soltar(&c);
    if (r < 0) return r;
    uint32_t ns = agbno, nn = len;
    if (en) {
        rec_livre(k, es, en);
        r = sbt_apagar_exato(v, &T_BNO, ag, k);
        if (r == 0) r = sbt_apagar_exato(v, &T_CNT, ag, k);
        ns = es;
        nn += en;
    }
    if (r == 0 && dn) {
        rec_livre(k, ds, dn);
        r = sbt_apagar_exato(v, &T_BNO, ag, k);
        if (r == 0) r = sbt_apagar_exato(v, &T_CNT, ag, k);
        nn += dn;
    }
    if (r == 0) {
        rec_livre(k, ns, nn);
        r = sbt_inserir(v, &T_BNO, ag, k);
        if (r == 0) r = sbt_inserir(v, &T_CNT, ag, k);
    }
    if (r == 0) r = agf_somar_livres(v, ag, (int32_t)len);
    if (r == 0) r = agf_longest(v, ag);
    if (r == 0) {
        /* lo que había en esos bloques ya no vale; y no pueden recibir datos en esta transacción:
         * si se cortara antes de confirmarla, su dueño anterior los seguiría usando */
        esquecer_bloco(v, xfs_fsb_setor(v, fsb_de(v, ag, agbno)), (uint64_t)len << (v->blocklog - 9));
        if (v->tx) v->tx->liberou = true;
    }
    return r;
}

/* ---- la AGFL: bloques de reserva para los árboles de libres */

static int fl_obter(xvol_t *v, uint32_t ag, uint32_t *agbno)
{
    xbuf_t *agf, *agfl;
    int r = ag_cab(v, ag, CAB_AGF, &agf);
    if (r < 0) return r;
    r = ag_cab(v, ag, CAB_AGFL, &agfl);
    if (r < 0) { xfs_buf_soltar(agf); return r; }
    uint32_t prim = be32(agf->dados + 40), n = be32(agf->dados + 48), tam = agfl_tam(v);
    if (!n || prim >= tam) r = xfs_corrompido(v, "AGFL vacía", ag);
    else {
        *agbno = be32(agfl->dados + 36 + prim * 4);
        pbe32(agf->dados + 40, (prim + 1) % tam);
        pbe32(agf->dados + 48, n - 1);
        r = sujar_todo(v, agf);
    }
    xfs_buf_soltar(agf);
    xfs_buf_soltar(agfl);
    return r;
}

/* Un bloque liberado de un árbol de libres: se olvida si la transacción lo había cambiado. */
static void esquecer_bloco(xvol_t *v, uint64_t daddr, uint64_t n)
{
    xtx_t *t = v->tx;
    for (uint32_t i = 0; t && i < t->n; ) {
        xbuf_t *b = t->bufs[i];
        if (b->daddr < daddr + n && daddr < b->daddr + b->tam / 512) {
            b->sujo = b->novo = b->ordenado = false;
            b->valido = false;
            xfs_buf_soltar(b);
            t->bufs[i] = t->bufs[--t->n];
            continue;
        }
        i++;
    }
    xfs_buf_invalidar(v, daddr, n);
}

static int fl_por(xvol_t *v, uint32_t ag, uint32_t agbno)
{
    xbuf_t *agf, *agfl;
    int r = ag_cab(v, ag, CAB_AGF, &agf);
    if (r < 0) return r;
    r = ag_cab(v, ag, CAB_AGFL, &agfl);
    if (r < 0) { xfs_buf_soltar(agf); return r; }
    uint32_t ult = be32(agf->dados + 44), n = be32(agf->dados + 48), tam = agfl_tam(v);
    if (n >= tam || ult >= tam) r = xfs_corrompido(v, "AGFL llena", ag);
    else {
        ult = (ult + 1) % tam;
        pbe32(agfl->dados + 36 + ult * 4, agbno);
        pbe32(agf->dados + 44, ult);
        pbe32(agf->dados + 48, n + 1);
        if (!n) pbe32(agf->dados + 40, ult);
        r = sujar_todo(v, agf);
        if (r == 0) r = sujar_todo(v, agfl);
    }
    xfs_buf_soltar(agf);
    xfs_buf_soltar(agfl);
    if (r == 0) esquecer_bloco(v, xfs_fsb_setor(v, fsb_de(v, ag, agbno)), v->bs / 512);
    return r;
}

/* Bloques que la AGFL necesita antes de cambiar los árboles de libres: cada inserción puede
 * dividir todos los niveles y crear una raíz nueva, y una operación hace varias. */
static uint32_t fl_minimo(const uint8_t *agf)
{
    return 2 * (be32(agf + 28) + 1) + 2 * (be32(agf + 32) + 1) + 4;
}

/* La AGFL con bastantes bloques (y no demasiados). */
static int fl_ajustar(xvol_t *v, uint32_t ag)
{
    for (int vueltas = 0; vueltas < 64; vueltas++) {
        xbuf_t *agf;
        int r = ag_cab(v, ag, CAB_AGF, &agf);
        if (r < 0) return r;
        uint32_t n = be32(agf->dados + 48), min = fl_minimo(agf->dados), tam = agfl_tam(v);
        uint32_t livres = be32(agf->dados + 52);
        xfs_buf_soltar(agf);
        if (min + 8 > tam) return xfs_corrompido(v, "árboles de libres demasiado altos para la AGFL", ag);
        if (n > tam - 8) {   /* casi llena: devuelve unos cuantos */
            uint32_t b;
            r = fl_obter(v, ag, &b);
            if (r == 0) r = livre_por(v, ag, b, 1);
            if (r < 0) return r;
            if (v->tx) v->tx->d_fdblocks -= 1;   /* ya contaba como libre en la AGFL */
            continue;
        }
        if (n >= min) return 0;
        /* rellenar desde el principio del tramo libre más largo */
        uint32_t quer = min - n + 4;
        if (livres < quer) return ERRO_SEM_ESPACO;
        sbc_t c;
        r = sbc_abrir(&c, v, &T_CNT, ag);
        if (r < 0) return r;
        uint8_t k[8];
        rec_livre(k, NULO_AGB, NULO_AGB);
        r = sbc_ir(&c, k);
        uint32_t s = 0, len = 0;
        if (r == 0 && c.i[0] >= 0) { s = be32(sbc_reg(&c)); len = be32(sbc_reg(&c) + 4); }
        sbc_soltar(&c);
        if (r < 0) return r;
        if (!len) return ERRO_SEM_ESPACO;
        if (quer > len) quer = len;
        r = livre_tirar(v, ag, s, quer);
        for (uint32_t i = 0; r == 0 && i < quer; i++) r = fl_por(v, ag, s + i);
        /* la AGFL no cuenta como ocupada: vuelven a sumarse a fdblocks */
        if (r == 0 && v->tx) v->tx->d_fdblocks += quer;
        if (r < 0) return r;
    }
    return xfs_corrompido(v, "AGFL que no se ajusta", ag);
}

/* ---- asignar */

/* Asigna en el grupo "ag" entre "min" y "max" bloques, empezando en "alvo" si se puede (y si no,
 * el tramo más pequeño que tenga "max", o el más largo). Con "alinh" > 1, exactamente "min" bloques
 * con el inicio alineado. Se guarda una reserva para la AGFL. */
static int alocar_ag(xvol_t *v, uint32_t ag, uint32_t alvo, uint32_t min, uint32_t max, uint32_t alinh,
                     uint32_t *agbno, uint32_t *len)
{
    int r = fl_ajustar(v, ag);
    if (r < 0) return r;
    xbuf_t *agf;
    r = ag_cab(v, ag, CAB_AGF, &agf);
    if (r < 0) return r;
    uint32_t livres = be32(agf->dados + 52), longo = be32(agf->dados + 56), reserva = fl_minimo(agf->dados) + 8;
    xfs_buf_soltar(agf);
    if (livres < min + reserva || longo < min) return ERRO_SEM_ESPACO;
    if (max > livres - reserva) max = livres - reserva;
    if (max < min) return ERRO_SEM_ESPACO;
    uint32_t s = 0, n = 0;
    sbc_t c;
    uint8_t k[8];
    if (alinh > 1) {
        r = sbc_abrir(&c, v, &T_BNO, ag);
        if (r < 0) return r;
        rec_livre(k, 0, 0);
        r = sbc_ir(&c, k);
        int t = r < 0 ? r : c.i[0] >= 0 ? 1 : sbc_prox(&c);
        for (; t == 1; t = sbc_prox(&c)) {
            uint32_t a = be32(sbc_reg(&c)), b = be32(sbc_reg(&c) + 4), x = (a + alinh - 1) / alinh * alinh;
            if ((uint64_t)x + min <= (uint64_t)a + b) { s = x; n = min; break; }
        }
        if (t < 0) r = t;
        sbc_soltar(&c);
        if (r < 0) return r;
        if (!n) return ERRO_SEM_ESPACO;
    } else {
        if (alvo < ag_tam(v, ag)) {   /* justo en el objetivo (detrás del último extent) */
            r = sbc_abrir(&c, v, &T_BNO, ag);
            if (r < 0) return r;
            rec_livre(k, alvo, 0);
            r = sbc_ir(&c, k);
            if (r == 0 && c.i[0] >= 0) {
                uint32_t a = be32(sbc_reg(&c)), b = be32(sbc_reg(&c) + 4);
                if (alvo >= a && alvo - a < b && a + b - alvo >= min) { s = alvo; n = a + b - alvo < max ? a + b - alvo : max; }
            }
            sbc_soltar(&c);
            if (r < 0) return r;
        }
        if (!n) {   /* el más pequeño que tenga "max"; si no hay, el más largo */
            r = sbc_abrir(&c, v, &T_CNT, ag);
            if (r < 0) return r;
            rec_livre(k, 0, max);
            r = sbc_ir(&c, k);
            int t = r < 0 ? r : c.i[0] >= 0 && be32(sbc_reg(&c) + 4) >= max ? 1 : sbc_prox(&c);
            if (t == 1) { s = be32(sbc_reg(&c)); n = max; }
            else if (t == 0) {
                rec_livre(k, NULO_AGB, NULO_AGB);
                r = sbc_ir(&c, k);
                if (r == 0 && c.i[0] >= 0 && be32(sbc_reg(&c) + 4) >= min) { s = be32(sbc_reg(&c)); n = be32(sbc_reg(&c) + 4); }
            } else r = t;
            sbc_soltar(&c);
            if (r < 0) return r;
            if (!n) return ERRO_SEM_ESPACO;
            if (n > max) n = max;
        }
    }
    r = livre_tirar(v, ag, s, n);
    if (r < 0) return r;
    *agbno = s;
    *len = n;
    return 0;
}

/* Asigna cerca del bloque "alvo" (cualquier grupo). Con "dados", los bloques van a recibir datos
 * antes de confirmar: no pueden ser de los liberados en esta transacción. */
static int alocar(xvol_t *v, uint64_t alvo, uint32_t min, uint32_t max, bool dados, uint64_t *fsb, uint32_t *len)
{
    if (dados && v->tx && v->tx->liberou) return xfs_corrompido(v, "datos en bloques liberados en la misma transacción", alvo);
    uint32_t ag0 = ag_de(v, alvo) < v->agcount ? ag_de(v, alvo) : 0;
    int r = ERRO_SEM_ESPACO;
    for (uint32_t k = 0; k < v->agcount; k++) {
        uint32_t ag = (ag0 + k) % v->agcount, agbno, n;
        r = alocar_ag(v, ag, k ? NULO_AGB : agbno_de(v, alvo), min, max, 1, &agbno, &n);
        if (r == ERRO_SEM_ESPACO) continue;
        if (r < 0) return r;
        *fsb = fsb_de(v, ag, agbno);
        *len = n;
        xfs_buf_invalidar(v, xfs_fsb_setor(v, *fsb), (uint64_t)n << (v->blocklog - 9));
        return 0;
    }
    return r;
}

static int liberar_fsb(xvol_t *v, uint64_t fsb, uint32_t n)
{
    if (!xfs_tramo_valido(v, fsb, n)) return xfs_corrompido(v, "tramo a liberar", fsb);
    uint32_t ag = ag_de(v, fsb);
    int r = fl_ajustar(v, ag);
    return r < 0 ? r : livre_por(v, ag, agbno_de(v, fsb), n);
}

/* ------------------------------------------------------------ inodos */

typedef struct { uint32_t ini; uint16_t buracos; uint8_t count, nlivres; uint64_t livres; } irec_t;

static void irec_ler(xvol_t *v, const uint8_t *p, irec_t *r)
{
    r->ini = be32(p);
    if (v->incompat & INC_SPINODES) { r->buracos = be16(p + 4); r->count = p[6]; r->nlivres = p[7]; }
    else { r->buracos = 0; r->count = INOS_TROZO; r->nlivres = (uint8_t)be32(p + 4); }
    r->livres = be64(p + 8);
}

static void irec_gravar(xvol_t *v, const irec_t *r, uint8_t *p)
{
    pbe32(p, r->ini);
    if (v->incompat & INC_SPINODES) { pbe16(p + 4, r->buracos); p[6] = r->count; p[7] = r->nlivres; }
    else pbe32(p + 4, r->nlivres);
    pbe64(p + 8, r->livres);
}

static uint32_t agino_de(xvol_t *v, uint64_t ino) { return (uint32_t)(ino & ((1ull << (v->agblklog + v->inopblog)) - 1)); }
static uint32_t ag_do_ino(xvol_t *v, uint64_t ino) { return (uint32_t)(ino >> (v->agblklog + v->inopblog)); }
static uint64_t ino_de(xvol_t *v, uint32_t ag, uint32_t agino) { return (uint64_t)ag << (v->agblklog + v->inopblog) | agino; }

static uint32_t blocos_trozo(xvol_t *v) { return INOS_TROZO * v->isz / v->bs; }

/* Busca el registro del árbol "t" (inobt o finobt) que contiene "agino" y lo deja en el cursor. */
static int irec_achar(sbc_t *c, uint32_t agino, irec_t *ir)
{
    uint8_t k[4];
    pbe32(k, agino);
    int r = sbc_ir(c, k);
    if (r < 0) return r;
    if (c->i[0] < 0) return ERRO_NAO_EXISTE;
    irec_ler(c->v, sbc_reg(c), ir);
    return agino - ir->ini < INOS_TROZO ? 0 : ERRO_NAO_EXISTE;
}

static int agi_somar(xvol_t *v, uint32_t ag, int32_t count, int32_t livres, uint32_t newino)
{
    xbuf_t *agi;
    int r = ag_cab(v, ag, CAB_AGI, &agi);
    if (r < 0) return r;
    pbe32(agi->dados + 16, (uint32_t)((int32_t)be32(agi->dados + 16) + count));
    pbe32(agi->dados + 28, (uint32_t)((int32_t)be32(agi->dados + 28) + livres));
    if (newino != NULO32) pbe32(agi->dados + 32, newino);
    r = sujar_todo(v, agi);
    xfs_buf_soltar(agi);
    if (v->tx) { v->tx->d_icount += count; v->tx->d_ifree += livres; }
    return r;
}

/* Un trozo nuevo de 64 inodos en el grupo: bloques alineados, inodos libres iniciados (van a su
 * sitio sin pasar por el diario; el diario lleva un icreate para rehacerlos) y su registro en el
 * inobt y el finobt. */
static int trozo_novo(xvol_t *v, uint32_t ag)
{
    uint32_t nb = blocos_trozo(v), al = v->inoalign > 1 ? v->inoalign : 1, agbno, n;
    if (v->tx->nicr >= TX_ICR_MAX) return ERRO_LIMITE;
    int r = alocar_ag(v, ag, NULO_AGB, nb, nb, al, &agbno, &n);
    if (r < 0) return r;
    uint32_t gen = agora() * 2654435761u + ++v->geracao;
    for (uint32_t k = 0; k < nb; k++) {
        uint64_t fsb = fsb_de(v, ag, agbno + k);
        xbuf_t *b;
        r = xfs_buf_novo(v, xfs_fsb_setor(v, fsb), v->bs, &b);
        if (r < 0) return r;
        for (uint32_t i = 0; i < v->bs / v->isz; i++) {
            uint8_t *p = b->dados + i * v->isz;
            pbe16(p, INODE_MAGIA);
            p[4] = 3;
            p[5] = FMT_EXTENTS;
            p[83] = FMT_EXTENTS;
            pbe32(p + 92, gen);
            pbe32(p + 96, NULO32);
            pbe64(p + 152, ino_de(v, ag, (agbno + k) << v->inopblog | i));
            memcpy(p + 160, v->uuid, 16);
        }
        /* la suma ya ahora: ino_iniciar los lee antes de confirmar */
        xfs_carimbar(v, b->dados, v->bs, 0, 0, v->bs);
        r = xfs_tx_ordenado(v, b);
        xfs_buf_soltar(b);
        if (r < 0) return r;
    }
    xtx_t *t = v->tx;
    t->icr[t->nicr].ag = ag;
    t->icr[t->nicr].agbno = agbno;
    t->icr[t->nicr].len = nb;
    t->icr[t->nicr].count = INOS_TROZO;
    t->icr[t->nicr].gen = gen;
    t->nicr++;
    irec_t ir = { agbno << v->inopblog, 0, INOS_TROZO, INOS_TROZO, NULO64 };
    uint8_t rec[16];
    irec_gravar(v, &ir, rec);
    r = sbt_inserir(v, &T_INO, ag, rec);
    if (r == 0 && (v->ro_compat & RO_FINOBT)) r = sbt_inserir(v, &T_FINO, ag, rec);
    if (r == 0) r = agi_somar(v, ag, INOS_TROZO, INOS_TROZO, ir.ini);
    return r;
}

/* Toma un inodo libre del grupo (0, ERRO_NAO_EXISTE si no hay ninguno, o error). */
static int ino_tomar_ag(xvol_t *v, uint32_t ag, uint64_t *ino)
{
    xbuf_t *agi;
    int r = ag_cab(v, ag, CAB_AGI, &agi);
    if (r < 0) return r;
    uint32_t livres = be32(agi->dados + 28);
    xfs_buf_soltar(agi);
    if (!livres) return ERRO_NAO_EXISTE;
    bool fino = (v->ro_compat & RO_FINOBT) != 0;
    sbc_t c;
    r = sbc_abrir(&c, v, fino ? &T_FINO : &T_INO, ag);
    if (r < 0) return r;
    uint8_t k[4];
    pbe32(k, 0);
    r = sbc_ir(&c, k);
    int t = r < 0 ? r : c.i[0] >= 0 ? 1 : sbc_prox(&c);
    irec_t ir;
    for (; t == 1; t = sbc_prox(&c)) {
        irec_ler(v, sbc_reg(&c), &ir);
        if (ir.nlivres) break;
    }
    sbc_soltar(&c);
    if (t < 0) return t;
    if (t != 1) return xfs_corrompido(v, "AGI con inodos libres que no están en el árbol", ag);
    int bit = -1;
    for (int i = 0; i < INOS_TROZO; i++)
        if ((ir.livres >> i & 1) && !(ir.buracos >> (i / 4) & 1)) { bit = i; break; }
    if (bit < 0) return xfs_corrompido(v, "registro de inodos sin libres", ir.ini);
    ir.livres &= ~(1ull << bit);
    ir.nlivres--;
    uint8_t rec[16];
    irec_gravar(v, &ir, rec);
    /* el inobt */
    r = sbc_abrir(&c, v, &T_INO, ag);
    if (r < 0) return r;
    irec_t x;
    r = irec_achar(&c, ir.ini, &x);
    if (r == 0 && x.ini != ir.ini) r = xfs_corrompido(v, "inobt", ir.ini);
    if (r == 0) r = sbc_atualizar(&c, rec);
    sbc_soltar(&c);
    if (r < 0) return r == ERRO_NAO_EXISTE ? xfs_corrompido(v, "inobt", ir.ini) : r;
    if (fino) {
        r = sbc_abrir(&c, v, &T_FINO, ag);
        if (r < 0) return r;
        r = irec_achar(&c, ir.ini, &x);
        if (r == 0) r = ir.nlivres ? sbc_atualizar(&c, rec) : sbc_apagar(&c);
        sbc_soltar(&c);
        if (r < 0) return r == ERRO_NAO_EXISTE ? xfs_corrompido(v, "finobt", ir.ini) : r;
    }
    r = agi_somar(v, ag, 0, -1, NULO32);
    if (r < 0) return r;
    *ino = ino_de(v, ag, ir.ini + (uint32_t)bit);
    return 0;
}

/* Un inodo libre, preferiblemente en el grupo "ag0" (si no hay, un trozo nuevo). */
static int ino_alocar(xvol_t *v, uint32_t ag0, uint64_t *ino)
{
    for (int fase = 0; fase < 2; fase++)
        for (uint32_t k = 0; k < v->agcount; k++) {
            uint32_t ag = (ag0 + k) % v->agcount;
            int r = ino_tomar_ag(v, ag, ino);
            if (r == 0) return 0;
            if (r != ERRO_NAO_EXISTE) return r;
            if (fase == 1) {
                /* los números de inodo tienen que caber en el grupo (un inodo es de 64 bits) */
                r = trozo_novo(v, ag);
                if (r == ERRO_SEM_ESPACO) continue;
                if (r < 0) return r;
                return ino_tomar_ag(v, ag, ino);
            }
        }
    return ERRO_SEM_ESPACO;
}

static int ino_devolver(xvol_t *v, uint64_t ino)
{
    uint32_t ag = ag_do_ino(v, ino), agino = agino_de(v, ino);
    if (ag >= v->agcount) return xfs_corrompido(v, "inodo a liberar", ino);
    sbc_t c;
    int r = sbc_abrir(&c, v, &T_INO, ag);
    if (r < 0) return r;
    irec_t ir;
    r = irec_achar(&c, agino, &ir);
    uint32_t bit = agino - ir.ini;
    if (r == 0 && (ir.livres >> bit & 1)) r = xfs_corrompido(v, "inodo liberado dos veces", ino);
    uint8_t rec[16];
    bool estava = ir.nlivres != 0;
    if (r == 0) {
        ir.livres |= 1ull << bit;
        ir.nlivres++;
        irec_gravar(v, &ir, rec);
        r = sbc_atualizar(&c, rec);
    }
    sbc_soltar(&c);
    if (r < 0) return r == ERRO_NAO_EXISTE ? xfs_corrompido(v, "inobt", ino) : r;
    if (v->ro_compat & RO_FINOBT) {
        if (estava) {
            r = sbc_abrir(&c, v, &T_FINO, ag);
            if (r < 0) return r;
            irec_t x;
            r = irec_achar(&c, agino, &x);
            if (r == 0) r = sbc_atualizar(&c, rec);
            sbc_soltar(&c);
            if (r == ERRO_NAO_EXISTE) r = xfs_corrompido(v, "finobt", ino);
        } else r = sbt_inserir(v, &T_FINO, ag, rec);
        if (r < 0) return r;
    }
    return agi_somar(v, ag, 0, 1, NULO32);
}

/* ---- campos del inodo */

static int ino_tocar(xvol_t *v, inode_t *i)
{
    uint32_t o = (uint32_t)(i->p - i->b->dados);
    return xfs_tx_sujar(v, i->b, o, o + v->isz);
}

static void ino_data(xvol_t *v, inode_t *i, uint32_t desl, uint32_t t)
{
    if (i->flags2 & DIFLAG2_BIGTIME) pbe64(i->p + desl, ((uint64_t)t + 2147483648ull) * 1000000000ull);
    else { pbe32(i->p + desl, t); pbe32(i->p + desl + 4, 0); }
    (void)v;
}

static void ino_mudou(xvol_t *v, inode_t *i, bool conteudo)
{
    uint32_t t = agora();
    ino_data(v, i, 48, t);                   /* ctime */
    if (conteudo) ino_data(v, i, 40, t);     /* mtime */
    pbe64(i->p + 104, be64(i->p + 104) + 1); /* di_changecount */
}

static void ino_tam(inode_t *i, uint64_t tam) { pbe64(i->p + 56, tam); i->tam = tam; }
static void ino_somar_blocos(inode_t *i, int64_t d) { pbe64(i->p + 64, (uint64_t)((int64_t)be64(i->p + 64) + d)); }
static uint32_t ino_links(inode_t *i) { return be32(i->p + 16); }
static void ino_fixar_links(inode_t *i, uint32_t n) { pbe32(i->p + 16, n); }

static void ino_fixar_nextents(inode_t *i, uint64_t n)
{
    if (i->flags2 & DIFLAG2_NREXT64) pbe64(i->p + 24, n);
    else pbe32(i->p + 76, (uint32_t)n);
    i->nextents = n;
}

/* Inicia un inodo recién tomado. */
static int ino_iniciar(xvol_t *v, uint64_t ino, uint16_t modo, uint32_t uid, uint32_t gid, uint32_t links, inode_t *i)
{
    int r = xfs_inode_ler(v, ino, i);
    if (r < 0) return r;
    if (be16(i->p + 2)) { xfs_inode_soltar(i); return xfs_corrompido(v, "inodo libre en uso", ino); }
    r = ino_tocar(v, i);
    if (r < 0) { xfs_inode_soltar(i); return r; }
    uint8_t *p = i->p;
    uint32_t gen = be32(p + 92) + 1, unl = be32(p + 96);
    memset(p + 2, 0, v->isz - 2);
    pbe16(p + 2, modo);
    p[4] = 3;
    p[5] = FMT_EXTENTS;
    pbe32(p + 8, uid);
    pbe32(p + 12, gid);
    pbe32(p + 16, links);
    p[83] = FMT_EXTENTS;
    pbe32(p + 92, gen);
    pbe32(p + 96, unl);
    pbe64(p + 104, 1);
    uint64_t f2 = 0;
    if (v->incompat & INC_BIGTIME) f2 |= DIFLAG2_BIGTIME;
    if (v->incompat & INC_NREXT64) f2 |= DIFLAG2_NREXT64;
    pbe64(p + 120, f2);
    pbe64(p + 152, ino);
    memcpy(p + 160, v->uuid, 16);
    i->modo = modo;
    i->formato = FMT_EXTENTS;
    i->flags = 0;
    i->flags2 = f2;
    i->tam = 0;
    i->nextents = 0;
    i->fork_tam = v->isz - 176;
    uint32_t t = agora();
    ino_data(v, i, 32, t);
    ino_data(v, i, 40, t);
    ino_data(v, i, 48, t);
    ino_data(v, i, 144, t);
    return 0;
}

/* ------------------------------------------------------------ el mapa de un fichero */

typedef struct { uint64_t off, fsb; uint32_t n; bool nao_escrito; } mext_t;

typedef struct {
    mext_t   *e;
    uint32_t  n, cap;
    uint64_t *velhos;          /* bloques del bmbt que había al cargar */
    uint32_t  nvelhos, capvelhos;
} mapa_t;

static void mapa_liberar(mapa_t *m)
{
    if (m->e) kfree(m->e);
    if (m->velhos) kfree(m->velhos);
    memset(m, 0, sizeof *m);
}

static int mapa_crescer(mapa_t *m, uint32_t n)
{
    if (n <= m->cap) return 0;
    uint32_t cap = m->cap ? m->cap : 16;
    while (cap < n) cap *= 2;
    mext_t *e = kmalloc(cap * sizeof *e);
    if (!e) return ERRO_SEM_MEMORIA;
    if (m->e) { memcpy(e, m->e, m->n * sizeof *e); kfree(m->e); }
    m->e = e;
    m->cap = cap;
    return 0;
}

static int mapa_add_velho(mapa_t *m, uint64_t fsb)
{
    if (m->nvelhos == m->capvelhos) {
        uint32_t cap = m->capvelhos ? m->capvelhos * 2 : 8;
        uint64_t *n = kmalloc(cap * sizeof *n);
        if (!n) return ERRO_SEM_MEMORIA;
        if (m->velhos) { memcpy(n, m->velhos, m->nvelhos * sizeof *n); kfree(m->velhos); }
        m->velhos = n;
        m->capvelhos = cap;
    }
    m->velhos[m->nvelhos++] = fsb;
    return 0;
}

static int mapa_add(mapa_t *m, const xfs_extent_t *x)
{
    int r = mapa_crescer(m, m->n + 1);
    if (r < 0) return r;
    mext_t *e = &m->e[m->n++];
    e->off = x->ini;
    e->fsb = x->bloco;
    e->n = (uint32_t)x->n;
    e->nao_escrito = x->tipo == XFS_EXT_NAO_ESCRITO;
    return 0;
}

/* Todos los extents de la bifurcación de datos (y los bloques del bmbt, para reutilizarlos). */
static int mapa_carregar(xvol_t *v, inode_t *i, mapa_t *m)
{
    memset(m, 0, sizeof *m);
    if (i->formato == FMT_LOCAL) return 0;
    xfs_extent_t x;
    if (i->formato == FMT_EXTENTS) {
        for (uint64_t k = 0; k < i->nextents; k++) {
            xfs_ext_ler(i->fork + k * 16, &x);
            if (!x.n || !xfs_tramo_valido(v, x.bloco, x.n)) { mapa_liberar(m); return xfs_corrompido(v, "extent", i->ino); }
            int r = mapa_add(m, &x);
            if (r < 0) { mapa_liberar(m); return r; }
        }
        return 0;
    }
    if (i->formato != FMT_BTREE) return xfs_corrompido(v, "formato de datos", i->ino);
    /* bmbt: cada nivel de izquierda a derecha; la hoja da los extents */
    uint32_t nivel = be16(i->fork), nr = be16(i->fork + 2), maxr = (i->fork_tam - 4) / 16;
    if (!nivel || !nr || nr > maxr || nivel > ALTURA_MAX) return xfs_corrompido(v, "raíz del bmbt", i->ino);
    uint64_t prim = be64(i->fork + 4 + maxr * 8);
    int r = 0;
    for (int l = (int)nivel - 1; l >= 0 && r == 0; l--) {
        uint64_t fsb = prim, prox_nivel = NULO64;
        uint32_t guarda = 0;
        while (fsb != NULO64 && r == 0) {
            if (++guarda > (1u << 24)) { r = xfs_corrompido(v, "bmbt en bucle", i->ino); break; }
            xbuf_t *b;
            r = xfs_bmbt_ler(v, i, fsb, (uint32_t)l, &b);
            if (r < 0) break;
            r = mapa_add_velho(m, fsb);
            uint32_t n = be16(b->dados + 6);
            if (l == 0)
                for (uint32_t k = 0; k < n && r == 0; k++) {
                    xfs_ext_ler(b->dados + BMBT_CAB + k * 16, &x);
                    if (!x.n || !xfs_tramo_valido(v, x.bloco, x.n)) r = xfs_corrompido(v, "extent", i->ino);
                    else r = mapa_add(m, &x);
                }
            else if (prox_nivel == NULO64 && n) prox_nivel = be64(b->dados + BMBT_CAB + ((v->bs - BMBT_CAB) / 16) * 8);
            fsb = be64(b->dados + 16);
            xfs_buf_soltar(b);
        }
        prim = prox_nivel;
    }
    if (r == 0 && m->n != i->nextents) r = xfs_corrompido(v, "bmbt con otro número de extents", i->ino);
    if (r < 0) mapa_liberar(m);
    return r;
}

static void ext_gravar(uint8_t *p, const mext_t *e)
{
    uint64_t l0 = (uint64_t)(e->nao_escrito ? 1 : 0) << 63 | (e->off & ((1ull << 54) - 1)) << 9 | (e->fsb >> 43);
    uint64_t l1 = (e->fsb & ((1ull << 43) - 1)) << 21 | (e->n & EXT_MAX);
    pbe64(p, l0);
    pbe64(p + 8, l1);
}

/* Junta los extents seguidos (en el fichero y en el disco, del mismo tipo y del mismo grupo). */
static void mapa_juntar(xvol_t *v, mapa_t *m)
{
    uint32_t w = 0;
    for (uint32_t k = 0; k < m->n; k++) {
        mext_t *a = w ? &m->e[w - 1] : NULL, *b = &m->e[k];
        if (a && a->off + a->n == b->off && a->fsb + a->n == b->fsb && a->nao_escrito == b->nao_escrito &&
            (uint64_t)a->n + b->n <= EXT_MAX && ag_de(v, a->fsb) == ag_de(v, b->fsb + b->n - 1)) {
            a->n += b->n;
            continue;
        }
        m->e[w++] = *b;
    }
    m->n = w;
}

/* Un bloque (o varios seguidos) que se va a escribir entero: se olvida lo que hubiera en memoria. */
static int bloco_novo(xvol_t *v, uint64_t fsb, uint32_t n, xbuf_t **b)
{
    uint64_t s = xfs_fsb_setor(v, fsb);
    esquecer_bloco(v, s, (uint64_t)n << (v->blocklog - 9));
    return xfs_buf_novo(v, s, n << v->blocklog, b);
}

/* El bloque donde está el inodo (para asignar cerca). */
static uint64_t ino_fsb(xvol_t *v, uint64_t ino) { return fsb_de(v, ag_do_ino(v, ino), agino_de(v, ino) >> v->inopblog); }

static void bmbt_cab(xvol_t *v, xbuf_t *b, uint64_t ino, uint32_t nivel, uint32_t n, uint64_t esq, uint64_t dir)
{
    uint8_t *p = b->dados;
    pbe32(p, BMA3_MAGIA);
    pbe16(p + 4, (uint16_t)nivel);
    pbe16(p + 6, (uint16_t)n);
    pbe64(p + 8, esq);
    pbe64(p + 16, dir);
    pbe64(p + 24, b->daddr);
    memcpy(p + 40, v->uuid, 16);
    pbe64(p + 56, ino);
}

/* Guarda el mapa en la bifurcación de datos del inodo (ya en la transacción): en el inodo si
 * cabe; si no, un bmbt nuevo con las hojas repartidas por igual (en los bloques del anterior
 * mientras haya). Los bloques del bmbt que sobran se liberan. */
static int mapa_guardar(xvol_t *v, inode_t *i, mapa_t *m)
{
    mapa_juntar(v, m);
    uint32_t cabe = i->fork_tam / 16, usados = 0, total = 0, niv = 0, cont[ALTURA_MAX];
    uint64_t *blocos = NULL;
    int r = 0;
    if (m->n > cabe) {
        uint32_t porb = (v->bs - BMBT_CAB) / 16, raiz = (i->fork_tam - 4) / 16, n = m->n;
        while (n > raiz) {
            if (niv == ALTURA_MAX - 1) return xfs_corrompido(v, "bmbt demasiado alto", i->ino);
            n = (n + porb - 1) / porb;
            cont[niv++] = n;
            total += n;
        }
        blocos = kmalloc(total * sizeof *blocos);
        uint64_t *chaves = kmalloc(total * sizeof *chaves);
        if (!blocos || !chaves) { if (blocos) kfree(blocos); if (chaves) kfree(chaves); return ERRO_SEM_MEMORIA; }
        for (uint32_t j = 0; j < total && r == 0; j++) {
            if (usados < m->nvelhos) { blocos[j] = m->velhos[usados++]; continue; }
            uint32_t got;
            r = alocar(v, j ? blocos[j - 1] + 1 : ino_fsb(v, i->ino), 1, 1, false, &blocos[j], &got);
            if (r == 0) ino_somar_blocos(i, 1);
        }
        /* nivel 0 (hojas) y los de encima; "base" es el primer bloque del nivel en blocos[] */
        uint32_t base = 0, nfilhos = m->n, basef = 0;
        for (uint32_t l = 0; l < niv && r == 0; l++) {
            uint32_t k = cont[l];
            for (uint32_t j = 0; j < k && r == 0; j++) {
                uint32_t a = (uint32_t)((uint64_t)j * nfilhos / k), z = (uint32_t)((uint64_t)(j + 1) * nfilhos / k);
                xbuf_t *b;
                r = bloco_novo(v, blocos[base + j], 1, &b);
                if (r < 0) break;
                bmbt_cab(v, b, i->ino, l, z - a, j ? blocos[base + j - 1] : NULO64, j + 1 < k ? blocos[base + j + 1] : NULO64);
                for (uint32_t q = a; q < z; q++) {
                    if (l == 0) ext_gravar(b->dados + BMBT_CAB + (q - a) * 16, &m->e[q]);
                    else {
                        pbe64(b->dados + BMBT_CAB + (q - a) * 8, chaves[basef + q]);
                        pbe64(b->dados + BMBT_CAB + porb * 8 + (q - a) * 8, blocos[basef + q]);
                    }
                }
                chaves[base + j] = l == 0 ? m->e[a].off : chaves[basef + a];
                b->verificado = BMA3_MAGIA;
                r = sujar_todo(v, b);
                xfs_buf_soltar(b);
            }
            basef = base;
            base += k;
            nfilhos = k;
        }
        if (r == 0) {   /* la raíz en el inodo */
            uint32_t maxr = (i->fork_tam - 4) / 16;
            memset(i->fork, 0, i->fork_tam);
            pbe16(i->fork, (uint16_t)niv);
            pbe16(i->fork + 2, (uint16_t)nfilhos);
            for (uint32_t q = 0; q < nfilhos; q++) {
                pbe64(i->fork + 4 + q * 8, chaves[basef + q]);
                pbe64(i->fork + 4 + maxr * 8 + q * 8, blocos[basef + q]);
            }
            i->p[5] = FMT_BTREE;
            i->formato = FMT_BTREE;
        }
        kfree(chaves);
        kfree(blocos);
        if (r < 0) return r;
    } else {
        memset(i->fork, 0, i->fork_tam);
        for (uint32_t q = 0; q < m->n; q++) ext_gravar(i->fork + q * 16, &m->e[q]);
        i->p[5] = FMT_EXTENTS;
        i->formato = FMT_EXTENTS;
    }
    ino_fixar_nextents(i, m->n);
    for (uint32_t j = usados; j < m->nvelhos && r == 0; j++) {
        r = liberar_fsb(v, m->velhos[j], 1);
        ino_somar_blocos(i, -1);
    }
    m->nvelhos = usados;   /* los que quedan siguen siendo del bmbt */
    return r;
}

/* El primer extent que acaba después del bloque "fb" del fichero. */
static uint32_t mapa_achar(const mapa_t *m, uint64_t fb)
{
    uint32_t a = 0, z = m->n;
    while (a < z) {
        uint32_t c = (a + z) / 2;
        if (m->e[c].off + m->e[c].n <= fb) a = c + 1; else z = c;
    }
    return a;
}

static int mapa_inserir(mapa_t *m, uint32_t k, const mext_t *e)
{
    int r = mapa_crescer(m, m->n + 1);
    if (r < 0) return r;
    memmove(&m->e[k + 1], &m->e[k], (m->n - k) * sizeof *e);
    m->e[k] = *e;
    m->n++;
    return 0;
}

/* Parte el extent k en el bloque "em" del fichero (si cae dentro). */
static int mapa_partir(mapa_t *m, uint32_t k, uint64_t em)
{
    mext_t e = m->e[k];
    if (em <= e.off || em >= e.off + e.n) return 0;
    mext_t d = e;
    d.off = em;
    d.fsb += em - e.off;
    d.n = (uint32_t)(e.off + e.n - em);
    m->e[k].n = (uint32_t)(em - e.off);
    return mapa_inserir(m, k + 1, &d);
}

/* ------------------------------------------------------------ datos */

/* Escribe en los bloques [fsb, fsb + nb) (los bloques fb... del fichero) los bytes de
 * [pos, pos + n) que les tocan, de "buf" (o ceros si es NULL); el resto de cada bloque se lee del
 * disco o, con "novo", queda a ceros. "tmp" es un bloque. */
static int gravar_blocos(xvol_t *v, uint64_t fsb, uint64_t fb, uint32_t nb, uint64_t pos, const uint8_t *buf,
                         uint64_t n, bool novo, uint8_t *tmp)
{
    uint32_t spb = v->bs / 512;
    for (uint32_t k = 0; k < nb; ) {
        uint64_t ini = (fb + k) << v->blocklog, fimb = ini + v->bs;
        uint64_t a = pos > ini ? pos : ini, b = pos + n < fimb ? pos + n : fimb;
        int r;
        if (buf && a == ini && b == fimb) {   /* bloques enteros seguidos: de una vez */
            uint32_t q = 1;
            while (k + q < nb && q * spb < DIRETO_MAX && ((fb + k + q + 1) << v->blocklog) <= pos + n) q++;
            r = xfs_gravar_setores(v, xfs_fsb_setor(v, fsb + k), q * spb, buf + (ini - pos));
            if (r < 0) return ERRO_ACESSO;
            k += q;
            continue;
        }
        if (novo || (a == ini && b == fimb)) memset(tmp, 0, v->bs);
        else if (xfs_ler_setores(v, xfs_fsb_setor(v, fsb + k), spb, tmp) < 0) return ERRO_ACESSO;
        if (a < b) {
            if (buf) memcpy(tmp + (a - ini), buf + (a - pos), (size_t)(b - a));
            else memset(tmp + (a - ini), 0, (size_t)(b - a));
        }
        if (xfs_gravar_setores(v, xfs_fsb_setor(v, fsb + k), spb, tmp) < 0) return ERRO_ACESSO;
        k++;
    }
    return 0;
}

/* Pone a cero los bytes [de, ate) que estén en bloques escritos (al alargar un fichero, lo que
 * quedó detrás del final antiguo no se puede ver). */
static int zerar(xvol_t *v, const mapa_t *m, uint64_t de, uint64_t ate, uint8_t *tmp)
{
    if (de >= ate) return 0;
    uint64_t b0 = de >> v->blocklog, b1 = (ate + v->bs - 1) >> v->blocklog;
    for (uint32_t k = mapa_achar(m, b0); k < m->n && m->e[k].off < b1; k++) {
        const mext_t *e = &m->e[k];
        if (e->nao_escrito) continue;
        uint64_t a = e->off > b0 ? e->off : b0, z = e->off + e->n < b1 ? e->off + e->n : b1;
        int r = gravar_blocos(v, e->fsb + (a - e->off), a, (uint32_t)(z - a), de, NULL, ate - de, false, tmp);
        if (r < 0) return r;
    }
    return 0;
}

/* Escribe [pos, pos + n) en el fichero: asigna los huecos (cerca del extent anterior), convierte
 * en escritos los trozos sin escribir que toca y escribe los datos (antes de confirmar). */
static int dados_escrever(xvol_t *v, inode_t *i, mapa_t *m, uint64_t pos, const uint8_t *buf, uint32_t n, uint8_t *tmp)
{
    int r = 0;
    if (pos > i->tam) r = zerar(v, m, i->tam, pos, tmp);
    uint64_t b0 = pos >> v->blocklog, b1 = (pos + n + v->bs - 1) >> v->blocklog;
    for (uint64_t fb = b0; fb < b1 && r == 0; ) {
        uint32_t k = mapa_achar(m, fb);
        uint64_t len;
        if (k < m->n && m->e[k].off <= fb) {
            uint64_t fim = m->e[k].off + m->e[k].n < b1 ? m->e[k].off + m->e[k].n : b1;
            len = fim - fb;
            bool novo = m->e[k].nao_escrito;
            if (novo) {   /* el trozo que se escribe pasa a estar escrito */
                r = mapa_partir(m, k, fb);
                if (r == 0 && m->e[k].off < fb) k++;
                if (r == 0) r = mapa_partir(m, k, fim);
                if (r < 0) break;
                m->e[k].nao_escrito = false;
            }
            r = gravar_blocos(v, m->e[k].fsb + (fb - m->e[k].off), fb, (uint32_t)len, pos, buf, n, novo, tmp);
        } else {
            uint64_t fim = k < m->n && m->e[k].off < b1 ? m->e[k].off : b1;
            uint64_t quer = fim - fb, alvo = ino_fsb(v, i->ino), fsb;
            if (quer > EXT_MAX) quer = EXT_MAX;
            if (k) alvo = m->e[k - 1].fsb + m->e[k - 1].n + (fb - m->e[k - 1].off - m->e[k - 1].n);
            if (!xfs_fsb_valido(v, alvo)) alvo = ino_fsb(v, i->ino);
            uint32_t got;
            r = alocar(v, alvo, 1, (uint32_t)quer, true, &fsb, &got);
            if (r < 0) break;
            mext_t e = { fb, fsb, got, false };
            r = mapa_inserir(m, k, &e);
            if (r < 0) break;
            ino_somar_blocos(i, got);
            len = got;
            r = gravar_blocos(v, fsb, fb, got, pos, buf, n, true, tmp);
        }
        fb += len;
    }
    return r;
}

/* Libera los bloques del fichero desde el bloque "fb" (como mucho "max" extents, desde el final).
 * true en *falta si quedan. */
static int dados_liberar(xvol_t *v, inode_t *i, mapa_t *m, uint64_t fb, uint32_t max, bool *falta)
{
    *falta = false;
    for (uint32_t feitos = 0; m->n && m->e[m->n - 1].off + m->e[m->n - 1].n > fb; feitos++) {
        if (feitos == max) { *falta = true; break; }
        mext_t *e = &m->e[m->n - 1];
        uint64_t ini = e->off >= fb ? e->off : fb;
        uint32_t q = (uint32_t)(e->off + e->n - ini);
        int r = liberar_fsb(v, e->fsb + (ini - e->off), q);
        if (r < 0) return r;
        ino_somar_blocos(i, -(int64_t)q);
        if (ini == e->off) m->n--;
        else e->n -= q;
    }
    return 0;
}

/* ------------------------------------------------------------ carpetas */

/* Las entradas de una carpeta en memoria (sin "." ni ".."), en el orden del disco. */
typedef struct { uint64_t ino; uint32_t nome; uint8_t nlen, ftipo; } dent_t;
typedef struct {
    dent_t  *e;
    uint32_t n, cap;
    uint8_t *nomes;
    uint32_t nn, capn;
    uint64_t pai;
} dlista_t;

static void dl_liberar(dlista_t *l)
{
    if (l->e) kfree(l->e);
    if (l->nomes) kfree(l->nomes);
    memset(l, 0, sizeof *l);
}

static int dl_add(dlista_t *l, uint64_t ino, const uint8_t *nome, uint32_t nl, uint8_t ft)
{
    if (l->n == l->cap) {
        uint32_t cap = l->cap ? l->cap * 2 : 32;
        dent_t *e = kmalloc(cap * sizeof *e);
        if (!e) return ERRO_SEM_MEMORIA;
        if (l->e) { memcpy(e, l->e, l->n * sizeof *e); kfree(l->e); }
        l->e = e;
        l->cap = cap;
    }
    if (l->nn + nl > l->capn) {
        uint32_t cap = l->capn ? l->capn : 1024;
        while (cap < l->nn + nl) cap *= 2;
        uint8_t *x = kmalloc(cap);
        if (!x) return ERRO_SEM_MEMORIA;
        if (l->nomes) { memcpy(x, l->nomes, l->nn); kfree(l->nomes); }
        l->nomes = x;
        l->capn = cap;
    }
    memcpy(l->nomes + l->nn, nome, nl);
    dent_t *e = &l->e[l->n++];
    e->ino = ino;
    e->nome = l->nn;
    e->nlen = (uint8_t)nl;
    e->ftipo = ft;
    l->nn += nl;
    return 0;
}

static int dl_achar(const dlista_t *l, const uint8_t *nome, uint32_t nl)
{
    for (uint32_t k = 0; k < l->n; k++)
        if (l->e[k].nlen == nl && memcmp(l->nomes + l->e[k].nome, nome, nl) == 0) return (int)k;
    return -1;
}

static void dl_tirar(dlista_t *l, uint32_t k)
{
    memmove(&l->e[k], &l->e[k + 1], (l->n - k - 1) * sizeof *l->e);
    l->n--;
}

static int dir_carregar(xvol_t *v, inode_t *d, dlista_t *l)
{
    memset(l, 0, sizeof *l);
    dentrada_t *e = kmalloc(sizeof *e);
    if (!e) return ERRO_SEM_MEMORIA;
    int r = 0;
    l->pai = NULO64;
    if (d->formato == FMT_LOCAL) {
        r = xfs_sf_entrada(v, d, 0, e, &l->pai);
        if (r > 0) r = 0;
    }
    uint64_t pos = 0;
    while (r == 0 && (r = xfs_dir_proxima(v, d, &pos, e)) == 1) {
        if (e->nlen == 1 && e->nome[0] == '.') { r = 0; continue; }
        if (e->nlen == 2 && e->nome[0] == '.' && e->nome[1] == '.') { l->pai = e->ino; r = 0; continue; }
        r = dl_add(l, e->ino, e->nome, e->nlen, e->ftipo);
    }
    kfree(e);
    if (r == 0 && l->pai == NULO64) r = xfs_corrompido(v, "carpeta sin «..»", d->ino);
    if (r < 0) dl_liberar(l);
    return r;
}

static uint32_t ent_tam(uint32_t nl) { return (8 + 1 + nl + 1 + 2 + 7) & ~7u; }

/* Ordena de menor a mayor (montículo: sin recursión ni memoria aparte). */
static void ordenar64(uint64_t *a, uint32_t n)
{
    for (uint32_t k = n / 2; k-- > 0; ) {
        for (uint32_t p = k; ; ) {
            uint32_t f = 2 * p + 1;
            if (f >= n) break;
            if (f + 1 < n && a[f + 1] > a[f]) f++;
            if (a[p] >= a[f]) break;
            uint64_t t = a[p]; a[p] = a[f]; a[f] = t; p = f;
        }
    }
    for (uint32_t z = n; z-- > 1; ) {
        uint64_t t = a[0]; a[0] = a[z]; a[z] = t;
        for (uint32_t p = 0; ; ) {
            uint32_t f = 2 * p + 1;
            if (f >= z) break;
            if (f + 1 < z && a[f + 1] > a[f]) f++;
            if (a[p] >= a[f]) break;
            t = a[p]; a[p] = a[f]; a[f] = t; p = f;
        }
    }
}

/* El plano de una carpeta rehecha. Las entradas (0 = ".", 1 = "..", luego las de la lista) van
 * seguidas en los bloques de datos; las hojas, ordenadas por hash. */
typedef struct {
    uint32_t  N, ndados, nfolhas, nlivres, nnos;   /* nnos: nodos del da-btree (0 = forma leaf/block) */
    uint32_t  niveis, cont_no[ALTURA_MAX];          /* nodos por nivel (de abajo arriba) */
    bool      bloco;                                /* forma block (un solo bloque con las hojas) */
    uint32_t *desl;                                 /* desplazamiento de cada entrada en su bloque */
    uint32_t *prim;                                 /* primera entrada de cada bloque de datos (ndados + 1) */
    uint64_t *hs;                                   /* hash << 32 | dirección, ordenado */
    uint16_t *melhor;                               /* hueco libre de cada bloque de datos */
} plano_t;

static void plano_liberar(plano_t *p)
{
    if (p->desl) kfree(p->desl);
    if (p->prim) kfree(p->prim);
    if (p->hs) kfree(p->hs);
    if (p->melhor) kfree(p->melhor);
    memset(p, 0, sizeof *p);
}

static void ent_nome(const dlista_t *l, uint32_t k, const uint8_t **nome, uint32_t *nl)
{
    static const uint8_t pontos[2] = { '.', '.' };
    if (k < 2) { *nome = pontos; *nl = k + 1; return; }
    *nome = l->nomes + l->e[k - 2].nome;
    *nl = l->e[k - 2].nlen;
}

static int plano_fazer(xvol_t *v, const dlista_t *l, plano_t *p)
{
    memset(p, 0, sizeof *p);
    uint32_t N = l->n + 2, soma = 0;
    p->N = N;
    for (uint32_t k = 0; k < N; k++) { const uint8_t *nm; uint32_t nl; ent_nome(l, k, &nm, &nl); soma += ent_tam(nl); }
    p->bloco = 64 + soma + 8 * N + 8 <= v->dirbs;
    uint32_t limite = p->bloco ? v->dirbs - 8 - 8 * N : v->dirbs;
    p->desl = kmalloc(N * 4);
    p->hs = kmalloc(N * 8);
    if (!p->desl || !p->hs) { plano_liberar(p); return ERRO_SEM_MEMORIA; }
    /* los bloques de datos */
    uint32_t db = 0, off = 64, cap = 16;
    p->prim = kmalloc(cap * 4);
    if (!p->prim) { plano_liberar(p); return ERRO_SEM_MEMORIA; }
    p->prim[0] = 0;
    for (uint32_t k = 0; k < N; k++) {
        const uint8_t *nm;
        uint32_t nl;
        ent_nome(l, k, &nm, &nl);
        uint32_t t = ent_tam(nl);
        if (off + t > limite) {
            db++;
            if (db + 1 >= cap) {
                uint32_t *x = kmalloc(cap * 2 * 4);
                if (!x) { plano_liberar(p); return ERRO_SEM_MEMORIA; }
                memcpy(x, p->prim, cap * 4);
                kfree(p->prim);
                p->prim = x;
                cap *= 2;
            }
            p->prim[db] = k;
            off = 64;
        }
        p->desl[k] = off;
        p->hs[k] = (uint64_t)xfs_da_hash(nm, nl) << 32 | (uint32_t)((((uint64_t)db << (v->blocklog + v->dirblklog)) + off) >> 3);
        off += t;
    }
    p->ndados = db + 1;
    p->prim[p->ndados] = N;
    p->melhor = kmalloc(p->ndados * 2);
    if (!p->melhor) { plano_liberar(p); return ERRO_SEM_MEMORIA; }
    for (uint32_t b = 0; b < p->ndados; b++) {
        uint32_t k = p->prim[b + 1] - 1;
        const uint8_t *nm;
        uint32_t nl;
        ent_nome(l, k, &nm, &nl);
        p->melhor[b] = (uint16_t)(limite - p->desl[k] - ent_tam(nl));
    }
    ordenar64(p->hs, N);
    if (p->bloco) return 0;
    /* forma leaf si las hojas caben en un bloque con los "bests"; si no, node */
    if (64 + 8 * N + 2 * p->ndados + 4 <= v->dirbs) { p->nfolhas = 1; return 0; }
    uint32_t capf = (v->dirbs - 64) / 8;
    p->nfolhas = (N + capf - 1) / capf;
    if (p->nfolhas < 2) p->nfolhas = 2;   /* con nodos, al menos dos hojas debajo de la raíz */
    uint32_t c = p->nfolhas;
    while (c > 1) {
        if (p->niveis == ALTURA_MAX - 1) { plano_liberar(p); return ERRO_LIMITE; }
        c = (c + capf - 1) / capf;
        p->cont_no[p->niveis++] = c;
        p->nnos += c;
    }
    uint32_t porl = (v->dirbs - 64) / 2;
    p->nlivres = (p->ndados + porl - 1) / porl;
    return 0;
}

/* Bloques lógicos (en bloques del sistema) de la carpeta según el plano: los de datos, la zona
 * de hojas (en node: la raíz, las hojas y los demás nodos) y la de libres. */
static uint32_t plano_blocos(xvol_t *v, const plano_t *p, uint64_t *saida)
{
    uint32_t dfsb = 1u << v->dirblklog, n = 0;
    uint64_t L = DIR_FOLHA_DESL >> v->blocklog, F = DIR_LIVRE_DESL >> v->blocklog;
    for (uint32_t b = 0; b < p->ndados; b++) saida[n++] = (uint64_t)b * dfsb;
    if (!p->bloco)
        for (uint32_t b = 0; b < p->nfolhas + p->nnos; b++) saida[n++] = L + (uint64_t)b * dfsb;
    for (uint32_t b = 0; b < p->nlivres; b++) saida[n++] = F + (uint64_t)b * dfsb;
    return n;
}

static void da_cab(xvol_t *v, uint8_t *t, uint64_t daddr, uint64_t ino, uint16_t magia, uint32_t forw, uint32_t back)
{
    pbe32(t, forw);
    pbe32(t + 4, back);
    pbe16(t + 8, magia);
    pbe64(t + 16, daddr);
    memcpy(t + 32, v->uuid, 16);
    pbe64(t + 48, ino);
}

/* El contenido del bloque lógico número "q" del plano (en el orden de plano_blocos). */
static void plano_gerar(xvol_t *v, inode_t *d, const dlista_t *l, const plano_t *p, uint32_t q, uint64_t daddr,
                        const uint64_t *logicos, uint8_t *t)
{
    memset(t, 0, v->dirbs);
    uint32_t dfsb = 1u << v->dirblklog;
    uint64_t L = DIR_FOLHA_DESL >> v->blocklog;
    if (q < p->ndados) {   /* bloque de datos */
        pbe32(t, p->bloco ? DIR_BLOCO_V5 : DIR_DADOS_V5);
        pbe64(t + 8, daddr);
        memcpy(t + 24, v->uuid, 16);
        pbe64(t + 40, d->ino);
        uint32_t fim = 64;
        for (uint32_t k = p->prim[q]; k < p->prim[q + 1]; k++) {
            const uint8_t *nm;
            uint32_t nl;
            ent_nome(l, k, &nm, &nl);
            uint8_t *e = t + p->desl[k];
            pbe64(e, k == 0 ? d->ino : k == 1 ? l->pai : l->e[k - 2].ino);
            e[8] = (uint8_t)nl;
            memcpy(e + 9, nm, nl);
            e[9 + nl] = k < 2 ? 2 : l->e[k - 2].ftipo;
            pbe16(e + ent_tam(nl) - 2, (uint16_t)p->desl[k]);
            fim = p->desl[k] + ent_tam(nl);
        }
        uint32_t livre = p->melhor[q];
        if (livre) {
            pbe16(t + fim, 0xFFFF);
            pbe16(t + fim + 2, (uint16_t)livre);
            pbe16(t + fim + livre - 2, (uint16_t)fim);
            pbe16(t + 48, (uint16_t)fim);
            pbe16(t + 50, (uint16_t)livre);
        }
        if (p->bloco) {
            uint8_t *h = t + v->dirbs - 8 - 8 * p->N;
            for (uint32_t k = 0; k < p->N; k++) { pbe32(h + 8 * k, (uint32_t)(p->hs[k] >> 32)); pbe32(h + 8 * k + 4, (uint32_t)p->hs[k]); }
            pbe32(t + v->dirbs - 8, p->N);
        }
        return;
    }
    q -= p->ndados;
    if (q < p->nfolhas + p->nnos) {
        if (!p->nnos) {   /* forma leaf: una hoja con los "bests" */
            da_cab(v, t, daddr, d->ino, FOLHA1_V5, 0, 0);
            pbe16(t + 56, (uint16_t)p->N);
            for (uint32_t k = 0; k < p->N; k++) { pbe32(t + 64 + 8 * k, (uint32_t)(p->hs[k] >> 32)); pbe32(t + 68 + 8 * k, (uint32_t)p->hs[k]); }
            uint8_t *bt = t + v->dirbs - 4 - 2 * p->ndados;
            for (uint32_t b = 0; b < p->ndados; b++) pbe16(bt + 2 * b, p->melhor[b]);
            pbe32(t + v->dirbs - 4, p->ndados);
            return;
        }
        /* forma node: [0] raíz, [1, nfolhas] hojas, después los demás nodos de abajo arriba */
        if (q >= 1 && q <= p->nfolhas) {
            uint32_t j = q - 1, a = (uint32_t)((uint64_t)j * p->N / p->nfolhas), z = (uint32_t)((uint64_t)(j + 1) * p->N / p->nfolhas);
            da_cab(v, t, daddr, d->ino, FOLHAN_V5, j + 1 < p->nfolhas ? (uint32_t)(L + (j + 2) * dfsb) : 0,
                   j ? (uint32_t)(L + j * dfsb) : 0);
            pbe16(t + 56, (uint16_t)(z - a));
            for (uint32_t k = a; k < z; k++) { pbe32(t + 64 + 8 * (k - a), (uint32_t)(p->hs[k] >> 32)); pbe32(t + 68 + 8 * (k - a), (uint32_t)p->hs[k]); }
            return;
        }
        /* un nodo: nivel "nv" (1 = encima de las hojas), número "j" dentro del nivel */
        uint32_t idx = q == 0 ? p->nfolhas + p->nnos - 1 : q - 1;   /* posición en [hojas, nodos...] */
        uint32_t base = p->nfolhas, nv = 1, abaixo = p->nfolhas, base_abaixo = 0;
        while (idx >= base + p->cont_no[nv - 1]) { base_abaixo = base; abaixo = p->cont_no[nv - 1]; base += p->cont_no[nv - 1]; nv++; }
        uint32_t j = idx - base, k = p->cont_no[nv - 1];
        /* posición en [hojas, nodos...] -> bloque lógico */
        #define POS_LOG(x) ((x) == p->nfolhas + p->nnos - 1 ? (uint32_t)L : (uint32_t)(L + ((x) + 1) * dfsb))
        da_cab(v, t, daddr, d->ino, NO_DA_V5, j + 1 < k ? POS_LOG(base + j + 1) : 0, j ? POS_LOG(base + j - 1) : 0);
        uint32_t a = (uint32_t)((uint64_t)j * abaixo / k), z = (uint32_t)((uint64_t)(j + 1) * abaixo / k);
        pbe16(t + 56, (uint16_t)(z - a));
        pbe16(t + 58, (uint16_t)nv);
        for (uint32_t f = a; f < z; f++) {
            /* el hash mayor del hijo f: el de la última hoja que cuelga de él */
            uint32_t ultima = f;   /* en el nivel de abajo */
            for (uint32_t m = nv - 1; m > 0; m--) {
                uint32_t km = p->cont_no[m - 1], abm = m == 1 ? p->nfolhas : p->cont_no[m - 2];
                ultima = (uint32_t)((uint64_t)(ultima + 1) * abm / km) - 1;
            }
            uint32_t zf = (uint32_t)((uint64_t)(ultima + 1) * p->N / p->nfolhas);
            pbe32(t + 64 + 8 * (f - a), (uint32_t)(p->hs[zf - 1] >> 32));
            pbe32(t + 68 + 8 * (f - a), POS_LOG(base_abaixo + f));
        }
        #undef POS_LOG
        (void)logicos;
        return;
    }
    q -= p->nfolhas + p->nnos;   /* índice de libres */
    uint32_t porl = (v->dirbs - 64) / 2, ini = q * porl, n = p->ndados - ini < porl ? p->ndados - ini : porl;
    pbe32(t, DIR_LIVRE_V5);
    pbe64(t + 8, daddr);
    memcpy(t + 24, v->uuid, 16);
    pbe64(t + 40, d->ino);
    pbe32(t + 48, ini);
    pbe32(t + 52, n);
    pbe32(t + 56, n);
    for (uint32_t b = 0; b < n; b++) pbe16(t + 64 + 2 * b, p->melhor[ini + b]);
}

/* ¿El bloque "fb" de la carpeta se queda (es de un bloque del plano que reutiliza el antiguo)? */
static bool dir_fica(uint32_t dfsb, const uint64_t *logicos, const uint64_t *fis, uint32_t nb, uint64_t fb)
{
    uint32_t a = 0, z = nb;
    while (a < z) {
        uint32_t c = (a + z) / 2;
        if (logicos[c] + dfsb <= fb) a = c + 1; else z = c;
    }
    return a < nb && logicos[a] <= fb && fis[a] != NULO64;
}

/* Rehace la carpeta "d" (ya en la transacción) con las entradas de "l": shortform si cabe en el
 * inodo, si no block, leaf o node. Los bloques que no cambian de sitio se reutilizan y solo se
 * escriben si cambia su contenido. */
static int dir_gravar(xvol_t *v, inode_t *d, const dlista_t *l)
{
    bool i8 = l->pai > 0xFFFFFFFFull;
    for (uint32_t k = 0; k < l->n; k++) if (l->e[k].ino > 0xFFFFFFFFull) i8 = true;
    uint32_t isz = i8 ? 8 : 4, sft = 2 + isz;
    for (uint32_t k = 0; k < l->n; k++) sft += 3 + l->e[k].nlen + 1 + isz;
    mapa_t m;
    int r = mapa_carregar(v, d, &m);
    if (r < 0) return r;
    if (sft <= d->fork_tam && l->n < 256) {   /* shortform */
        bool falta;
        r = dados_liberar(v, d, &m, 0, NULO32, &falta);
        for (uint32_t j = 0; j < m.nvelhos && r == 0; j++) { r = liberar_fsb(v, m.velhos[j], 1); ino_somar_blocos(d, -1); }
        mapa_liberar(&m);
        if (r < 0) return r;
        uint8_t *f = d->fork;
        memset(f, 0, d->fork_tam);
        uint32_t i8n = l->pai > 0xFFFFFFFFull;
        for (uint32_t k = 0; k < l->n; k++) i8n += l->e[k].ino > 0xFFFFFFFFull;
        f[0] = (uint8_t)l->n;
        f[1] = (uint8_t)(i8n > 255 ? 255 : i8n);
        if (i8) pbe64(f + 2, l->pai); else pbe32(f + 2, (uint32_t)l->pai);
        uint32_t pos = 2 + isz, off = 96;
        for (uint32_t k = 0; k < l->n; k++) {
            const dent_t *e = &l->e[k];
            f[pos] = e->nlen;
            pbe16(f + pos + 1, (uint16_t)off);
            memcpy(f + pos + 3, l->nomes + e->nome, e->nlen);
            f[pos + 3 + e->nlen] = e->ftipo;
            if (i8) pbe64(f + pos + 4 + e->nlen, e->ino); else pbe32(f + pos + 4 + e->nlen, (uint32_t)e->ino);
            pos += 3 + e->nlen + 1 + isz;
            off += ent_tam(e->nlen);
        }
        d->p[5] = FMT_LOCAL;
        d->formato = FMT_LOCAL;
        ino_fixar_nextents(d, 0);
        ino_tam(d, sft);
        return 0;
    }
    plano_t p;
    r = plano_fazer(v, l, &p);
    if (r < 0) { mapa_liberar(&m); return r; }
    uint32_t nb = p.ndados + (p.bloco ? 0 : p.nfolhas + p.nnos) + p.nlivres, dfsb = 1u << v->dirblklog;
    uint64_t *logicos = kmalloc(nb * 8), *fis = kmalloc(nb * 8);
    uint8_t *t = kmalloc(v->dirbs), *reuso = kmalloc(nb);
    if (!logicos || !fis || !t || !reuso) { r = ERRO_SEM_MEMORIA; goto fim; }
    plano_blocos(v, &p, logicos);
    /* los bloques que ya están donde tienen que estar se quedan */
    for (uint32_t q = 0; q < nb; q++) {
        fis[q] = NULO64;
        uint32_t k = mapa_achar(&m, logicos[q]);
        if (k < m.n && m.e[k].off <= logicos[q] && m.e[k].off + m.e[k].n >= logicos[q] + dfsb && !m.e[k].nao_escrito)
            fis[q] = m.e[k].fsb + (logicos[q] - m.e[k].off);
        reuso[q] = fis[q] != NULO64;
    }
    /* los demás bloques antiguos se liberan */
    for (uint32_t k = 0; k < m.n && r == 0; k++) {
        const mext_t *e = &m.e[k];
        for (uint32_t j = 0; j < e->n && r == 0; ) {
            if (dir_fica(dfsb, logicos, fis, nb, e->off + j)) { j++; continue; }
            uint32_t z = j + 1;
            while (z < e->n && !dir_fica(dfsb, logicos, fis, nb, e->off + z)) z++;
            r = liberar_fsb(v, e->fsb + j, z - j);
            ino_somar_blocos(d, -(int64_t)(z - j));
            j = z;
        }
    }
    /* y los nuevos se asignan (seguidos si un bloque de carpeta es de varios) */
    for (uint32_t q = 0; q < nb && r == 0; q++) {
        if (fis[q] != NULO64) continue;
        uint64_t alvo = q && fis[q - 1] != NULO64 ? fis[q - 1] + dfsb : ino_fsb(v, d->ino);
        uint32_t got;
        r = alocar(v, alvo, dfsb, dfsb, false, &fis[q], &got);
        if (r == 0) ino_somar_blocos(d, dfsb);
    }
    if (r < 0) goto fim;
    /* el contenido */
    for (uint32_t q = 0; q < nb && r == 0; q++) {
        uint64_t daddr = xfs_fsb_setor(v, fis[q]);
        plano_gerar(v, d, l, &p, q, daddr, logicos, t);
        bool da = q >= p.ndados && q < p.ndados + (p.bloco ? 0 : p.nfolhas + p.nnos);
        uint32_t crc = da ? 12 : 4, lsn = da ? 24 : 16;
        xbuf_t *b;
        if (reuso[q]) {
            r = xfs_buf_ler(v, daddr, v->dirbs, &b);
            if (r < 0) break;
            memcpy(t + crc, b->dados + crc, 4);
            memcpy(t + lsn, b->dados + lsn, 8);
            if (memcmp(t, b->dados, v->dirbs) == 0) { xfs_buf_soltar(b); continue; }
        } else {
            r = bloco_novo(v, fis[q], dfsb, &b);
            if (r < 0) break;
        }
        memcpy(b->dados, t, v->dirbs);
        b->verificado = q < p.ndados ? DIR_DADOS_V5 : da ? NO_DA_V5 : 0;
        r = sujar_todo(v, b);
        xfs_buf_soltar(b);
    }
    if (r < 0) goto fim;
    /* el mapa nuevo (se conservan los bloques del bmbt antiguo para reutilizarlos) */
    m.n = 0;
    for (uint32_t q = 0; q < nb && r == 0; q++) {
        mext_t e = { logicos[q], fis[q], dfsb, false };
        r = mapa_inserir(&m, m.n, &e);
    }
    if (r == 0) {
        ino_tam(d, p.bloco ? v->dirbs : (uint64_t)p.ndados * v->dirbs);
        r = mapa_guardar(v, d, &m);
    }
fim:
    if (logicos) kfree(logicos);
    if (fis) kfree(fis);
    if (t) kfree(t);
    if (reuso) kfree(reuso);
    plano_liberar(&p);
    mapa_liberar(&m);
    return r;
}

/* ------------------------------------------------------------ inodos: liberar */

/* Devuelve un inodo sin datos (la bifurcación de datos ya vacía) al grupo; los bloques de
 * atributos (forma extents) se liberan; con un árbol de atributos no se borra. */
static int ino_liberar(xvol_t *v, inode_t *i)
{
    int r = ino_tocar(v, i);
    if (r < 0) return r;
    uint8_t *p = i->p;
    if (p[82] && p[83] == FMT_BTREE) return ERRO_NAO_SUPORTADO;
    if (p[82] && p[83] == FMT_EXTENTS) {
        uint32_t n = (i->flags2 & DIFLAG2_NREXT64) ? be32(p + 76) : be16(p + 80);
        uint8_t *a = p + i->nucleo + ((uint32_t)p[82] << 3);
        if (n > (v->isz - i->nucleo - ((uint32_t)p[82] << 3)) / 16) return xfs_corrompido(v, "atributos", i->ino);
        for (uint32_t k = 0; k < n && r == 0; k++) {
            xfs_extent_t x;
            xfs_ext_ler(a + k * 16, &x);
            r = liberar_fsb(v, x.bloco, (uint32_t)x.n);
        }
        if (r < 0) return r;
    }
    uint32_t gen = be32(p + 92), unl = be32(p + 96);
    uint64_t f2 = be64(p + 120) & (DIFLAG2_BIGTIME | DIFLAG2_NREXT64);
    memset(p + 2, 0, 90);   /* de di_mode a di_flags */
    p[4] = 3;
    p[5] = FMT_EXTENTS;
    p[83] = FMT_EXTENTS;
    pbe32(p + 92, gen);
    pbe32(p + 96, unl);
    pbe64(p + 120, f2);
    memset(p + 128, 0, 16);
    memset(p + i->nucleo, 0, v->isz - i->nucleo);
    ino_data(v, i, 48, agora());
    pbe64(p + 104, be64(p + 104) + 1);
    return ino_devolver(v, i->ino);
}

/* ------------------------------------------------------------ estado del montaje */

typedef struct { uint64_t ino; uint32_t refs; } aberto_t;
typedef struct {
    aberto_t *ab;
    uint32_t  nab, capab;
    uint8_t  *tmp;          /* un bloque */
} esc_t;

static esc_t *esc(xvol_t *v) { return (esc_t *)v->esc; }

static bool aberto(xvol_t *v, uint64_t ino)
{
    esc_t *e = esc(v);
    for (uint32_t k = 0; k < e->nab; k++) if (e->ab[k].ino == ino) return true;
    return false;
}

static int aberto_por(xvol_t *v, uint64_t ino)
{
    esc_t *e = esc(v);
    for (uint32_t k = 0; k < e->nab; k++) if (e->ab[k].ino == ino) { e->ab[k].refs++; return 0; }
    if (e->nab == e->capab) {
        uint32_t cap = e->capab ? e->capab * 2 : 16;
        aberto_t *n = kmalloc(cap * sizeof *n);
        if (!n) return ERRO_SEM_MEMORIA;
        if (e->ab) { memcpy(n, e->ab, e->nab * sizeof *n); kfree(e->ab); }
        e->ab = n;
        e->capab = cap;
    }
    e->ab[e->nab].ino = ino;
    e->ab[e->nab].refs = 1;
    e->nab++;
    return 0;
}

static void aberto_tirar(xvol_t *v, uint64_t ino)
{
    esc_t *e = esc(v);
    for (uint32_t k = 0; k < e->nab; k++)
        if (e->ab[k].ino == ino) {
            if (!--e->ab[k].refs) e->ab[k] = e->ab[--e->nab];
            return;
        }
}

static int tx_abrir(xvol_t *v)
{
    if (!v->escrita) return ERRO_SO_LEITURA;
    if (v->erro_grave) return ERRO_ACESSO;
    v->lst_ino = 0;   /* el listado en curso puede haber cambiado */
    return xfs_tx_comecar(v);
}

static int tx_terminar(xvol_t *v, int r)
{
    if (r < 0) { xfs_tx_abortar(v); return r; }
    int c = xfs_tx_confirmar(v);
    if (c < 0) {
        klog("[XFS] %s: no se pudo escribir una transacción (%d): el volumen pasa a solo lectura\n", v->d->nome, c);
        v->escrita = false;
        return c;
    }
    return r;
}

/* ------------------------------------------------------------ rutas */

/* El padre de "rel" (cargado, con sus entradas) y el nombre final. */
typedef struct {
    inode_t  pai;
    dlista_t l;
    int      k;               /* la entrada con ese nombre o -1 */
    uint8_t  nome[256];
    uint32_t nl;
} alvo_t;

static void alvo_fechar(alvo_t *a)
{
    if (a->pai.b) xfs_inode_soltar(&a->pai);
    dl_liberar(&a->l);
}

static int alvo_abrir(xvol_t *v, const char *rel, alvo_t *a)
{
    memset(a, 0, sizeof *a);
    a->k = -1;
    size_t n = txt_tamanho(rel);
    while (n && rel[n - 1] == '/') n--;
    size_t barra = n;
    while (barra && rel[barra - 1] != '/') barra--;
    size_t nn = n - barra;
    if (!nn) return ERRO_ACESSO;   /* la raíz del volumen */
    if ((nn == 1 && rel[barra] == '.') || (nn == 2 && rel[barra] == '.' && rel[barra + 1] == '.')) return ERRO_INVALIDO;
    int nu = xfs_nome_para_disco(rel + barra, nn, a->nome, 255);
    if (nu <= 0) return ERRO_INVALIDO;
    for (size_t j = barra; j < n; j++) if (rel[j] == 0 || rel[j] == '/') return ERRO_INVALIDO;
    a->nl = (uint32_t)nu;
    char *pai = kmalloc(barra + 1);
    if (!pai) return ERRO_SEM_MEMORIA;
    memcpy(pai, rel, barra);
    pai[barra] = 0;
    int r = xfs_achar(v, pai, &a->pai);
    kfree(pai);
    if (r < 0) return r;
    if (!EH_PASTA(&a->pai)) { alvo_fechar(a); return ERRO_NAO_E_PASTA; }
    r = dir_carregar(v, &a->pai, &a->l);
    if (r < 0) { alvo_fechar(a); return r; }
    a->k = dl_achar(&a->l, a->nome, a->nl);
    if (a->k < 0 && (size_t)nu != nn) {   /* un nombre antiguo en Latin-1 */
        int k = dl_achar(&a->l, (const uint8_t *)rel + barra, (uint32_t)nn);
        if (k >= 0) { a->k = k; memcpy(a->nome, rel + barra, nn); a->nl = (uint32_t)nn; }
    }
    return 0;
}

static int alvo_inode(xvol_t *v, alvo_t *a, inode_t *i)
{
    if (a->k < 0) return ERRO_NAO_EXISTE;
    return xfs_inode_ler(v, a->l.e[a->k].ino, i);
}

/* ------------------------------------------------------------ tamaño */

/* Cambia el tamaño de un fichero. Al acortar, los bloques se liberan en varias transacciones
 * (64 extents en cada una: el tamaño nuevo va en la primera) y el final del último bloque se
 * pone a cero después. */
static int ino_cortar(xvol_t *v, uint64_t ino, uint64_t novo)
{
    uint8_t *tmp = esc(v)->tmp;
    for (bool primeira = true; ; primeira = false) {
        int r = tx_abrir(v);
        if (r < 0) return r;
        inode_t i;
        mapa_t m;
        memset(&m, 0, sizeof m);
        bool falta = false;
        uint64_t velho = 0;
        (void)velho;
        r = xfs_inode_ler(v, ino, &i);
        if (r == 0 && i.formato == FMT_LOCAL) r = ERRO_NAO_SUPORTADO;
        if (r == 0) {
            velho = i.tam;
            r = ino_tocar(v, &i);
            if (r == 0) r = mapa_carregar(v, &i, &m);
            if (r == 0 && novo > velho) r = zerar(v, &m, velho, novo, tmp);
            /* también los bloques detrás del final (reservados de más) */
            if (r == 0) r = dados_liberar(v, &i, &m, (novo + v->bs - 1) >> v->blocklog, 64, &falta);
            if (r == 0) r = mapa_guardar(v, &i, &m);
            if (r == 0 && primeira) { ino_tam(&i, novo); ino_mudou(v, &i, true); }
            xfs_inode_soltar(&i);
        }
        mapa_liberar(&m);
        r = tx_terminar(v, r);
        if (r < 0) return r;
        if (falta) continue;
        if (novo % v->bs) {   /* lo que queda del último bloque detrás del final, a cero */
            r = xfs_inode_ler(v, ino, &i);
            if (r < 0) return r;
            r = mapa_carregar(v, &i, &m);
            xfs_inode_soltar(&i);
            if (r == 0) r = zerar(v, &m, novo, (novo | (v->bs - 1)) + 1, tmp);
            mapa_liberar(&m);
        }
        return r;
    }
}

/* ------------------------------------------------------------ crear */

static int criar(xvol_t *v, const char *rel, bool pasta, uint64_t *saida)
{
    int r = tx_abrir(v);
    if (r < 0) return r;
    alvo_t a;
    r = alvo_abrir(v, rel, &a);
    if (r == 0 && a.k >= 0) r = ERRO_JA_EXISTE;
    if (r == 0 && ino_links(&a.pai) >= 0x7FFFFFFFu) r = ERRO_LIMITE;
    uint64_t ino = 0;
    if (r == 0) r = ino_alocar(v, ag_do_ino(v, a.pai.ino), &ino);
    if (r == 0) {
        uint32_t uid, gid;
        uint16_t modo;
        permisos_dono_novo(pasta, &uid, &gid, &modo);
        inode_t n;
        r = ino_iniciar(v, ino, (uint16_t)((pasta ? MODO_PASTA : MODO_ARQUIVO) | (modo & 07777)), uid, gid, pasta ? 2 : 1, &n);
        if (r == 0 && pasta) {   /* carpeta vacía: shortform con el padre */
            bool i8 = a.pai.ino > 0xFFFFFFFFull;
            n.fork[0] = 0;
            n.fork[1] = i8;
            if (i8) pbe64(n.fork + 2, a.pai.ino); else pbe32(n.fork + 2, (uint32_t)a.pai.ino);
            n.p[5] = FMT_LOCAL;
            n.formato = FMT_LOCAL;
            ino_tam(&n, i8 ? 10 : 6);
        }
        if (r == 0) {
            r = dl_add(&a.l, ino, a.nome, a.nl, pasta ? 2 : 1);
            xfs_inode_soltar(&n);
        }
    }
    if (r == 0) r = ino_tocar(v, &a.pai);
    if (r == 0) r = dir_gravar(v, &a.pai, &a.l);
    if (r == 0) {
        if (pasta) ino_fixar_links(&a.pai, ino_links(&a.pai) + 1);
        ino_mudou(v, &a.pai, true);
    }
    alvo_fechar(&a);
    r = tx_terminar(v, r);
    if (r == 0 && saida) *saida = ino;
    return r;
}

/* ------------------------------------------------------------ operaciones del VFS */

int xfs_e_abrir(xvol_t *v, const char *rel, int modo, void *arq, uint32_t *tamanho)
{
    xfs_arq_t *f = arq;
    memset(f, 0, sizeof *f);
    *tamanho = 0;
    bool escrever = (modo & (ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR | ABRIR_ACRESCENTAR)) != 0;
    if (escrever && !v->escrita) return ERRO_SO_LEITURA;
    inode_t i;
    int r = xfs_achar(v, rel, &i);
    bool criou = false;
    if (r == ERRO_NAO_EXISTE && (modo & ABRIR_CRIAR)) {
        uint64_t ino;
        r = criar(v, rel, false, &ino);
        if (r == 0) r = xfs_inode_ler(v, ino, &i);
        criou = r == 0;
    }
    if (r < 0) return r;
    if (EH_PASTA(&i)) r = ERRO_E_PASTA;
    else if (!EH_ARQUIVO(&i) && !EH_LIGACAO(&i)) r = ERRO_NAO_SUPORTADO;
    else if (i.flags & DIFLAG_REALTIME) r = ERRO_NAO_SUPORTADO;
    else if (escrever && (!EH_ARQUIVO(&i) || (i.flags & (DIFLAG_IMMUTABLE | DIFLAG_APPEND)) ||
                          (i.flags2 & (DIFLAG2_REFLINK | DIFLAG2_DAX)))) r = ERRO_ACESSO;
    uint64_t ino = i.ino, tam = i.tam;
    bool lig = EH_LIGACAO(&i);
    xfs_inode_soltar(&i);
    if (r < 0) return r;
    if ((modo & ABRIR_TRUNCAR) && tam) {
        r = ino_cortar(v, ino, 0);
        if (r < 0) return r;
        tam = 0;
    }
    r = aberto_por(v, ino);
    if (r < 0) return r;
    f->ino = ino;
    f->tam = tam;
    f->ligacao = lig;
    *tamanho = tam > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)tam;
    return criou ? 1 : 0;
}

void xfs_e_fechar(xvol_t *v, void *arq)
{
    xfs_arq_t *f = arq;
    if (f->ino) aberto_tirar(v, f->ino);
    f->ino = 0;
}

#define ESCRITA_TROZO (1024u * 1024u)   /* bytes por transacción al escribir */

int xfs_e_escrever(xvol_t *v, void *arq, uint32_t pos, const void *buf, uint32_t n, uint32_t *tamanho)
{
    xfs_arq_t *f = arq;
    uint32_t feito = 0;
    int r = 0;
    while (feito < n) {
        uint32_t q = n - feito < ESCRITA_TROZO ? n - feito : ESCRITA_TROZO;
        uint64_t p = (uint64_t)pos + feito;
        if (p + q > 0xFFFFFFFFull) { r = ERRO_SEM_ESPACO; break; }
        r = tx_abrir(v);
        if (r < 0) break;
        inode_t i;
        mapa_t m;
        memset(&m, 0, sizeof m);
        r = xfs_inode_ler(v, f->ino, &i);
        if (r == 0 && !EH_ARQUIVO(&i)) { xfs_inode_soltar(&i); r = ERRO_NAO_EXISTE; }
        if (r == 0) {
            r = ino_tocar(v, &i);
            if (r == 0) r = mapa_carregar(v, &i, &m);
            if (r == 0) r = dados_escrever(v, &i, &m, p, (const uint8_t *)buf + feito, q, esc(v)->tmp);
            if (r == 0) r = mapa_guardar(v, &i, &m);
            if (r == 0) {
                if (p + q > i.tam) ino_tam(&i, p + q);
                ino_mudou(v, &i, true);
                f->tam = i.tam;
            }
            xfs_inode_soltar(&i);
        }
        mapa_liberar(&m);
        f->ext_valido = false;
        r = tx_terminar(v, r);
        if (r < 0) break;
        feito += q;
    }
    *tamanho = f->tam > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)f->tam;
    if (r < 0 && !feito) return r;
    return (int)feito;
}

int xfs_e_truncar(xvol_t *v, void *arq, uint32_t tamanho)
{
    xfs_arq_t *f = arq;
    if (!v->escrita) return ERRO_SO_LEITURA;
    int r = ino_cortar(v, f->ino, tamanho);
    f->ext_valido = false;
    if (r == 0) f->tam = tamanho;
    return r;
}

int xfs_e_criar_pasta(xvol_t *v, const char *rel)
{
    return criar(v, rel, true, NULL);
}

/* Quita la entrada "a.k" de su carpeta (y la escribe). */
static int entrada_tirar(xvol_t *v, alvo_t *a, bool pasta)
{
    dl_tirar(&a->l, (uint32_t)a->k);
    a->k = -1;
    int r = ino_tocar(v, &a->pai);
    if (r == 0) r = dir_gravar(v, &a->pai, &a->l);
    if (r == 0) {
        if (pasta) ino_fixar_links(&a->pai, ino_links(&a->pai) - 1);
        ino_mudou(v, &a->pai, true);
    }
    return r;
}

int xfs_e_apagar(xvol_t *v, const char *rel)
{
    if (!v->escrita) return ERRO_SO_LEITURA;
    /* primero los datos, en las transacciones que hagan falta */
    for (;;) {
        alvo_t a;
        int r = alvo_abrir(v, rel, &a);
        inode_t i;
        if (r == 0) r = alvo_inode(v, &a, &i);
        alvo_fechar(&a);
        if (r < 0) return r;
        bool cortar = !EH_PASTA(&i) && ino_links(&i) <= 1 && i.formato != FMT_LOCAL && i.formato != FMT_DEV && i.nextents;
        uint64_t ino = i.ino;
        if (EH_PASTA(&i)) r = ERRO_E_PASTA;
        else if (aberto(v, ino)) r = ERRO_OCUPADO;
        else if (i.flags & (DIFLAG_IMMUTABLE | DIFLAG_APPEND)) r = ERRO_ACESSO;
        xfs_inode_soltar(&i);
        if (r < 0) return r;
        if (!cortar) break;
        r = ino_cortar(v, ino, 0);
        if (r < 0) return r;
        break;
    }
    int r = tx_abrir(v);
    if (r < 0) return r;
    alvo_t a;
    r = alvo_abrir(v, rel, &a);
    inode_t i;
    memset(&i, 0, sizeof i);
    if (r == 0) r = alvo_inode(v, &a, &i);
    if (r == 0 && EH_PASTA(&i)) r = ERRO_E_PASTA;
    if (r == 0) r = entrada_tirar(v, &a, false);
    if (r == 0) {
        uint32_t links = ino_links(&i);
        if (links > 1) {
            r = ino_tocar(v, &i);
            if (r == 0) { ino_fixar_links(&i, links - 1); ino_mudou(v, &i, false); }
        } else if (i.formato == FMT_EXTENTS && i.nextents) r = xfs_corrompido(v, "borrar un fichero con datos", i.ino);
        else r = ino_liberar(v, &i);
    }
    if (i.b) xfs_inode_soltar(&i);
    alvo_fechar(&a);
    return tx_terminar(v, r);
}

int xfs_e_remover_pasta(xvol_t *v, const char *rel)
{
    int r = tx_abrir(v);
    if (r < 0) return r;
    alvo_t a;
    r = alvo_abrir(v, rel, &a);
    inode_t i;
    memset(&i, 0, sizeof i);
    if (r == 0) r = alvo_inode(v, &a, &i);
    if (r == 0 && !EH_PASTA(&i)) r = ERRO_NAO_E_PASTA;
    if (r == 0) {
        dlista_t l;
        r = dir_carregar(v, &i, &l);
        if (r == 0 && l.n) r = ERRO_NAO_VAZIA;
        if (r == 0) {
            mapa_t m;
            r = mapa_carregar(v, &i, &m);
            bool falta;
            if (r == 0) r = ino_tocar(v, &i);
            if (r == 0) r = dados_liberar(v, &i, &m, 0, NULO32, &falta);
            for (uint32_t j = 0; j < m.nvelhos && r == 0; j++) { r = liberar_fsb(v, m.velhos[j], 1); ino_somar_blocos(&i, -1); }
            mapa_liberar(&m);
        }
        dl_liberar(&l);
    }
    if (r == 0) r = entrada_tirar(v, &a, true);
    if (r == 0) {
        i.formato = FMT_EXTENTS;
        r = ino_liberar(v, &i);
    }
    if (i.b) xfs_inode_soltar(&i);
    alvo_fechar(&a);
    return tx_terminar(v, r);
}

/* ¿"ino" (una carpeta) es "dir" o está por encima de ella? */
static int ancestral(xvol_t *v, uint64_t ino, uint64_t dir)
{
    for (uint32_t saltos = 0; saltos < 4096; saltos++) {
        if (dir == ino) return 1;
        if (dir == v->raiz) return 0;
        inode_t d;
        int r = xfs_inode_ler(v, dir, &d);
        if (r < 0) return r;
        uint64_t pai;
        r = xfs_dir_buscar_bytes(v, &d, (const uint8_t *)"..", 2, &pai);
        xfs_inode_soltar(&d);
        if (r < 0) return r;
        dir = pai;
    }
    return xfs_corrompido(v, "carpetas en bucle", dir);
}

int xfs_e_renomear(xvol_t *v, const char *de, const char *para)
{
    int r = tx_abrir(v);
    if (r < 0) return r;
    alvo_t a, b;
    memset(&b, 0, sizeof b);
    r = alvo_abrir(v, de, &a);
    if (r < 0) return tx_terminar(v, r);
    if (a.k < 0) { alvo_fechar(&a); return tx_terminar(v, ERRO_NAO_EXISTE); }
    r = alvo_abrir(v, para, &b);
    dent_t e = a.l.e[a.k];
    bool mesma = r == 0 && a.pai.ino == b.pai.ino;
    if (r == 0 && b.k >= 0) r = b.l.e[b.k].ino == e.ino ? 1 : ERRO_JA_EXISTE;
    bool pasta = e.ftipo == 2;
    inode_t m;
    memset(&m, 0, sizeof m);
    if (r == 0) {
        r = xfs_inode_ler(v, e.ino, &m);
        if (r == 0) pasta = EH_PASTA(&m);
    }
    if (r == 0 && pasta && !mesma) {
        int x = ancestral(v, e.ino, b.pai.ino);
        if (x < 0) r = x;
        else if (x) r = ERRO_INVALIDO;
    }
    if (r == 0 && mesma) {   /* la misma carpeta: cambia el nombre */
        dl_tirar(&a.l, (uint32_t)a.k);
        r = dl_add(&a.l, e.ino, b.nome, b.nl, e.ftipo);
        if (r == 0) r = ino_tocar(v, &a.pai);
        if (r == 0) r = dir_gravar(v, &a.pai, &a.l);
        if (r == 0) ino_mudou(v, &a.pai, true);
    } else if (r == 0) {
        r = entrada_tirar(v, &a, pasta);
        if (r == 0) r = dl_add(&b.l, e.ino, b.nome, b.nl, e.ftipo);
        if (r == 0) r = ino_tocar(v, &b.pai);
        if (r == 0) r = dir_gravar(v, &b.pai, &b.l);
        if (r == 0) {
            if (pasta) ino_fixar_links(&b.pai, ino_links(&b.pai) + 1);
            ino_mudou(v, &b.pai, true);
        }
        if (r == 0 && pasta) {   /* su ".." apunta al padre nuevo */
            dlista_t l;
            r = dir_carregar(v, &m, &l);
            if (r == 0) {
                l.pai = b.pai.ino;
                r = ino_tocar(v, &m);
                if (r == 0) r = dir_gravar(v, &m, &l);
                dl_liberar(&l);
            }
        }
    }
    if (r == 0) {
        r = ino_tocar(v, &m);
        if (r == 0) ino_mudou(v, &m, false);
    }
    if (m.b) xfs_inode_soltar(&m);
    alvo_fechar(&a);
    alvo_fechar(&b);
    return tx_terminar(v, r > 0 ? 0 : r);
}

int xfs_e_fixar_meta(xvol_t *v, const char *rel, int32_t uid, int32_t gid, int32_t modo)
{
    int r = tx_abrir(v);
    if (r < 0) return r;
    inode_t i;
    r = xfs_achar(v, rel, &i);
    if (r < 0) return tx_terminar(v, r);
    r = ino_tocar(v, &i);
    if (r == 0) {
        if (uid >= 0) pbe32(i.p + 8, (uint32_t)uid);
        if (gid >= 0) pbe32(i.p + 12, (uint32_t)gid);
        if (modo >= 0) { i.modo = (uint16_t)((i.modo & MODO_TIPO) | (modo & 07777)); pbe16(i.p + 2, i.modo); }
        ino_mudou(v, &i, false);
    }
    xfs_inode_soltar(&i);
    return tx_terminar(v, r);
}

int xfs_e_fixar_datas(xvol_t *v, const char *rel, uint32_t mod, uint32_t acesso)
{
    int r = tx_abrir(v);
    if (r < 0) return r;
    inode_t i;
    r = xfs_achar(v, rel, &i);
    if (r < 0) return tx_terminar(v, r);
    r = ino_tocar(v, &i);
    if (r == 0) {
        ino_mudou(v, &i, false);
        if (mod) ino_data(v, &i, 40, mod);
        if (acesso) ino_data(v, &i, 32, acesso);
    }
    xfs_inode_soltar(&i);
    return tx_terminar(v, r);
}

/* ------------------------------------------------------------ montar y desmontar */

const char *xfs_e_preparar(xvol_t *v)
{
    if (!v->v5) return "XFS v4";
    if (!v->ftype) return "carpetas sin tipo de entrada";
    if (v->versao & VER_BORG) return "nombres sin distinguir mayúsculas";
    if (v->isz * INOS_TROZO < v->bs || v->bs > 65536 || v->sectsize > 4096) return "geometría que no se admite";
    if (!v->diario_ok) return "diario en un estado desconocido";
    for (uint32_t ag = 0; ag < v->agcount; ag++) {
        xbuf_t *agi;
        if (ag_cab(v, ag, CAB_AGI, &agi) < 0) return "cabecera de grupo ilegible";
        bool pend = false;
        for (uint32_t k = 0; k < 64; k++) if (be32(agi->dados + 40 + 4 * k) != NULO32) pend = true;
        xfs_buf_soltar(agi);
        if (pend) return "inodos borrados por liberar";
        xbuf_t *agf;
        if (ag_cab(v, ag, CAB_AGF, &agf) < 0) return "cabecera de grupo ilegible";
        xfs_buf_soltar(agf);
    }
    esc_t *e = kcalloc(sizeof *e);
    if (!e) return "sin memoria";
    e->tmp = kmalloc(v->bs);
    if (!e->tmp) { kfree(e); return "sin memoria"; }
    if (xfs_diario_preparar(v) < 0) { kfree(e->tmp); kfree(e); return "no se pudo preparar el diario"; }
    v->esc = e;
    v->escrita = true;
    return NULL;
}

void xfs_e_liberar(xvol_t *v)
{
    esc_t *e = esc(v);
    if (!e) return;
    if (e->ab) kfree(e->ab);
    if (e->tmp) kfree(e->tmp);
    kfree(e);
    v->esc = NULL;
    v->escrita = false;
}

/* Al desmontar: los contadores del superbloque (con lazysbcount solo se escriben aquí) y el
 * registro de desmontar, que deja el diario limpio. */
int xfs_e_desmontar(xvol_t *v)
{
    if (!v->escrita || v->erro_grave) { xfs_e_liberar(v); return v->erro_grave ? ERRO_ACESSO : 0; }
    int r = xfs_tx_comecar(v);
    if (r == 0) {
        xbuf_t *b;
        r = xfs_buf_ler(v, 0, v->sectsize, &b);
        if (r == 0) {
            if (be64(b->dados + 128) != v->icount || be64(b->dados + 136) != v->ifree || be64(b->dados + 144) != v->fdblocks) {
                pbe64(b->dados + 128, v->icount);
                pbe64(b->dados + 136, v->ifree);
                pbe64(b->dados + 144, v->fdblocks);
                r = xfs_tx_sujar(v, b, 128, 152);
            }
            xfs_buf_soltar(b);
        }
        if (r < 0) xfs_tx_abortar(v);
        else r = xfs_tx_confirmar(v);
    }
    if (r == 0) r = xfs_diario_desmontar(v);
    if (r < 0) klog("[XFS] %s: no se pudo dejar el diario limpio al desmontar (%d)\n", v->d->nome, r);
    xfs_e_liberar(v);
    return r;
}
