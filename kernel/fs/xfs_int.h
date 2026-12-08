// SPDX-License-Identifier: GPL-3.0-only
/* xfs_int.h - lo que comparten los ficheros del driver XFS (D446, D623): xfs.c (montar y leer),
 * xfs_diario.c (reproducir y escribir el diario) y xfs_escrita.c (escribir).
 *
 * Implementación propia, escrita desde cero con la especificación pública «XFS Algorithms &
 * Data Structures»; no se copió código de Linux ni de xfsprogs (GPL-2.0-only). Solo se usan las
 * constantes y los formatos del disco, que no son código. No lo incluye nadie fuera del driver. */
#ifndef SAGUI_XFS_INT_H
#define SAGUI_XFS_INT_H
#include "xfs.h"
#include "montagem.h"
#include "console.h"
#include "crc32c.h"
#include "memoria.h"
#include "texto.h"

/* ------------------------------------------------------------ constantes del formato */

#define SB_MAGIA          0x58465342u   /* "XFSB" */
#define AGF_MAGIA         0x58414746u   /* "XAGF" */
#define AGI_MAGIA         0x58414749u   /* "XAGI" */
#define AGFL_MAGIA        0x5841464Cu   /* "XAFL" */
#define INODE_MAGIA       0x494Eu       /* "IN" */
#define BMAP_MAGIA        0x424D4150u   /* "BMAP": bloque del bmbt (v4) */
#define BMA3_MAGIA        0x424D4133u   /* "BMA3": bloque del bmbt (v5) */
#define ABTB_MAGIA        0x41425442u   /* "ABTB": bnobt (v4) */
#define AB3B_MAGIA        0x41423342u   /* "AB3B": bnobt (v5) */
#define ABTC_MAGIA        0x41425443u   /* "ABTC": cntbt (v4) */
#define AB3C_MAGIA        0x41423343u   /* "AB3C": cntbt (v5) */
#define IABT_MAGIA        0x49414254u   /* "IABT": inobt (v4) */
#define IAB3_MAGIA        0x49414233u   /* "IAB3": inobt (v5) */
#define FIBT_MAGIA        0x46494254u   /* "FIBT": finobt (v4) */
#define FIB3_MAGIA        0x46494233u   /* "FIB3": finobt (v5) */
#define RMB3_MAGIA        0x524D4233u   /* "RMB3": rmapbt */
#define R3FC_MAGIA        0x52334643u   /* "R3FC": refcountbt */
#define DIR_BLOCO_V4      0x58443242u   /* "XD2B": carpeta de un solo bloque */
#define DIR_BLOCO_V5      0x58444233u   /* "XDB3" */
#define DIR_DADOS_V4      0x58443244u   /* "XD2D": bloque de datos de una carpeta leaf/node */
#define DIR_DADOS_V5      0x58444433u   /* "XDD3" */
#define DIR_LIVRE_V4      0x58443246u   /* "XD2F": bloque de índice de libres (forma node) */
#define DIR_LIVRE_V5      0x58444633u   /* "XDF3" */
#define FOLHA1_V4         0xD2F1u       /* bloque de hojas único (forma leaf) */
#define FOLHA1_V5         0x3DF1u
#define FOLHAN_V4         0xD2FFu       /* hoja de un da-btree (forma node) */
#define FOLHAN_V5         0x3DFFu
#define NO_DA_V4          0xFEBEu       /* nodo interior del da-btree */
#define NO_DA_V5          0x3EBEu
#define ATTR_FOLHA_V5     0x3BEEu       /* hoja de atributos (v5) */
#define ATTR_REMOTO_MAGIA 0x5841524Du   /* "XARM": bloque remoto de atributos (v5) */
#define LIGACAO_MAGIA     0x58534C4Du   /* "XSLM": cabecera de los bloques de un enlace simbólico (v5) */
#define DQUOT_MAGIA       0x4451u       /* "DQ": cuotas */
#define DIARIO_MAGIA      0xFEEDBABEu   /* cabecera de un registro del diario */

/* sb_versionnum: la versión en los 4 bits bajos y estas marcas. */
#define VER_ATTR        0x0010
#define VER_NLINK       0x0020
#define VER_QUOTA       0x0040
#define VER_ALIGN       0x0080
#define VER_DALIGN      0x0100
#define VER_SHARED      0x0200
#define VER_LOGV2       0x0400
#define VER_SECTOR      0x0800
#define VER_EXTFLG      0x1000   /* hay extents sin escribir */
#define VER_DIRV2       0x2000   /* carpetas versión 2 (las únicas que se admiten) */
#define VER_BORG        0x4000   /* nombres sin distinguir mayúsculas (ASCII): otro hash */
#define VER_MOREBITS    0x8000   /* sb_features2 vale */

/* sb_features2 (v4): las que no cambian cómo se lee. */
#define F2_LAZYSBCOUNT  0x0002
#define F2_ATTR2        0x0008
#define F2_PROJID32     0x0080
#define F2_CRC          0x0100
#define F2_FTYPE        0x0200
#define F2_CONHECIDAS   (F2_LAZYSBCOUNT | F2_ATTR2 | F2_PROJID32 | F2_FTYPE)

/* sb_features_ro_compat (v5). */
#define RO_FINOBT       0x0001
#define RO_RMAPBT       0x0002
#define RO_REFLINK      0x0004
#define RO_INOBTCNT     0x0008

/* sb_features_incompat (v5). */
#define INC_FTYPE       0x0001
#define INC_SPINODES    0x0002
#define INC_META_UUID   0x0004
#define INC_BIGTIME     0x0008
#define INC_NEEDSREPAIR 0x0010
#define INC_NREXT64     0x0020
#define INC_EXCHRANGE   0x0040
#define INC_PARENT      0x0080
#define INC_METADIR     0x0100
#define INC_LEGIVEIS    (INC_FTYPE | INC_SPINODES | INC_META_UUID | INC_BIGTIME | INC_NREXT64)

/* di_format */
#define FMT_DEV         0
#define FMT_LOCAL       1
#define FMT_EXTENTS     2
#define FMT_BTREE       3

/* di_flags y di_flags2 */
#define DIFLAG_REALTIME  0x0001
#define DIFLAG_IMMUTABLE 0x0008
#define DIFLAG_APPEND    0x0010
#define DIFLAG2_DAX      0x0001
#define DIFLAG2_REFLINK  0x0002
#define DIFLAG2_COWEXT   0x0004
#define DIFLAG2_BIGTIME  0x0008
#define DIFLAG2_NREXT64  0x0010

#define MODO_TIPO       0xF000
#define MODO_PASTA      0x4000
#define MODO_ARQUIVO    0x8000
#define MODO_LIGACAO    0xA000

#define DIR_FOLHA_DESL  (1ull << 35)   /* XFS_DIR2_LEAF_OFFSET: 32 GB del espacio de la carpeta */
#define DIR_LIVRE_DESL  (1ull << 36)   /* XFS_DIR2_FREE_OFFSET: 64 GB (índice de libres) */
#define NULO64          0xFFFFFFFFFFFFFFFFull
#define NULO32          0xFFFFFFFFu
#define ALTURA_MAX      9              /* niveles de un árbol B+ como mucho (más = disco estropeado) */
#define LIGACAO_MAX     1024           /* destino de un enlace simbólico (XFS_SYMLINK_MAXLEN) */
#define SALTOS_MAX      8              /* enlaces simbólicos seguidos en una ruta */
#define CAM_MAX         (LIGACAO_MAX + 4 * CAMINHO_MAX + 8)
#define NBUF            48             /* búferes limpios que se guardan por volumen */
#define NBUF_MAX        4096           /* búferes como mucho (los de una transacción no se reciclan) */
#define JANELA          128            /* sectores de la ventana de lectura anticipada (64 KB) */
#define DIRETO_MIN      (32u * 1024u)  /* desde aquí, la lectura va directa al destino */
#define DIRETO_MAX      256            /* sectores por llamada a disco_ler (128 KB) */
#define DIARIO_BUSCA    16384          /* sectores que se miran hacia atrás buscando el último registro */

/* ------------------------------------------------------------ enteros del disco */

static inline uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static inline uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static inline uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
static inline uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static inline uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static inline uint64_t le64(const uint8_t *p) { return (uint64_t)le32(p + 4) << 32 | le32(p); }
static inline void pbe16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static inline void pbe32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static inline void pbe64(uint8_t *p, uint64_t v) { pbe32(p, (uint32_t)(v >> 32)); pbe32(p + 4, (uint32_t)v); }
static inline void ple16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void ple32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static inline void ple64(uint8_t *p, uint64_t v) { ple32(p, (uint32_t)v); ple32(p + 4, (uint32_t)(v >> 32)); }

/* Un valor de 64 bits para klog (que no tiene %llu): las dos mitades en hexadecimal. */
#define X64(x) (uint32_t)((uint64_t)(x) >> 32), (uint32_t)(x)

/* ------------------------------------------------------------ el volumen */

/* Un búfer de metadatos: "tam" bytes desde el sector "daddr" del volumen. Los que cambia una
 * transacción quedan "sujos" (con el tramo cambiado en [suj_ini, suj_fim)) y no se reciclan
 * hasta que la transacción los graba. */
typedef struct xbuf {
    uint64_t daddr;
    uint32_t tam, cap;
    uint32_t refs;          /* quién lo está usando ahora: no se puede reciclar */
    uint32_t uso;           /* reloj del LRU */
    uint32_t verificado;    /* magia del tipo ya comprobada (y su suma): 0 = sin comprobar */
    bool     valido;
    bool     sujo;          /* cambiado en la transacción abierta (fase 2) */
    bool     novo;          /* bloque recién formateado: se registra entero */
    bool     ordenado;      /* se graba en su sitio pero no va al diario (trozos de inodos con icreate) */
    uint16_t tipo;          /* tipo para el diario (XFS_BLFT_*) */
    uint32_t suj_ini, suj_fim;
    uint64_t *partes;       /* bloques de un búfer repartido (NULL = seguido desde daddr) */
    uint32_t npartes, tam_parte;
    uint8_t *dados;
} xbuf_t;

/* Sectores que cambió la reproducción del diario sin grabarlos todavía (o nunca, si el volumen
 * es de solo lectura): las lecturas los ven encima del disco. Tabla hash por sector. */
typedef struct sob {
    struct sob *prox;
    uint64_t    setor;
    uint8_t     d[512];
} sob_t;
#define SOB_HASH 1024

typedef struct xvol xvol_t;
struct xtx;

struct xvol {
    disco_t *d;
    bool     v5;
    uint32_t versao, features2, incompat, ro_compat, log_incompat;
    uint32_t bs, blocklog;              /* bloque del sistema de archivos */
    uint32_t sectsize;
    uint32_t isz, inodelog, inopblog;   /* inodos */
    uint32_t agblocks, agblklog, agcount;
    uint64_t dblocks, fdblocks, rblocks, icount, ifree;
    uint64_t logstart;
    uint32_t logblocks, logsect, logsunit;
    uint64_t raiz;                      /* número del inodo raíz */
    uint32_t dirbs, dirblklog;          /* bloque de carpeta: bs << dirblklog */
    uint32_t inoalign;                  /* alineación de los trozos de inodos (bloques) */
    uint16_t qflags;
    bool     ftype;                     /* las entradas de carpeta llevan el tipo (un byte) */
    uint8_t  uuid[16];                  /* el que llevan los metadatos v5 (sb_meta_uuid si INC_META_UUID) */
    uint8_t  sb_uuid[16];               /* sb_uuid (el del diario) */
    char     rotulo[16];
    uint32_t bmbt_cab;                  /* cabecera de un bloque del bmbt: 24 (v4) o 72 (v5) */
    uint32_t da_cab;                    /* cabecera de hojas y nodos del da-btree: 16 o 64 */
    uint32_t dados_cab;                 /* cabecera de un bloque de datos de carpeta: 16 o 64 */
    xbuf_t **buf;                       /* los búferes (crece hasta NBUF_MAX dentro de una transacción) */
    uint32_t nbuf, nbuf_cap;
    uint32_t relogio;
    uint32_t erros_soma;                /* sumas CRC32C que fallaron desde el montaje */
    /* el listado sigue donde paró (listar(i + 1) después de listar(i)) */
    uint64_t lst_ino, lst_pos;
    int      lst_indice;
    /* ventana de lectura anticipada de los datos de archivo */
    uint8_t *ra;
    uint64_t ra_setor;
    uint32_t ra_n;
    /* D623: sectores reproducidos del diario que aún no están en el disco */
    sob_t  **sob;
    uint32_t sob_n;
    /* D623: el diario (cabeza donde se escribe el siguiente registro) */
    bool     diario_ok;                 /* se sabe dónde está la cabeza y el diario está limpio */
    uint32_t log_cab, log_ciclo, log_ant;   /* bloque (de 512) y ciclo de la cabeza; registro anterior */
    uint32_t log_hsize;                 /* tamaño de un registro (h_size) */
    /* D623: escritura */
    bool     escrita;                   /* montado para escribir */
    bool     erro_grave;                /* algo falló a medias: no se escribe más */
    struct xtx *tx;                     /* transacción abierta */
    uint32_t geracao;
    void    *esc;                       /* estado de xfs_escrita.c */
};

/* Un inodo leído: los bytes siguen en su búfer (con una referencia, hasta xfs_inode_soltar). */
typedef struct {
    uint64_t       ino;
    xbuf_t        *b;
    uint8_t       *p;
    uint16_t       modo, flags;
    uint8_t        formato, versao;
    uint64_t       tam, nextents, flags2;
    uint8_t       *fork;               /* bifurcación de datos */
    uint32_t       fork_tam;
    uint32_t       nucleo;             /* 176 (v3) o 100 */
} inode_t;

#define EH_PASTA(i)   (((i)->modo & MODO_TIPO) == MODO_PASTA)
#define EH_ARQUIVO(i) (((i)->modo & MODO_TIPO) == MODO_ARQUIVO)
#define EH_LIGACAO(i) (((i)->modo & MODO_TIPO) == MODO_LIGACAO)

typedef struct {
    uint64_t ino;
    uint8_t  nlen;
    uint8_t  ftipo;
    uint8_t  nome[256];
} dentrada_t;

/* ------------------------------------------------------------ xfs.c */

int      xfs_corrompido(xvol_t *v, const char *que, uint64_t onde);
uint32_t xfs_soma(const uint8_t *b, uint32_t tam, uint32_t desl);
bool     xfs_soma_ok(xvol_t *v, const uint8_t *b, uint32_t tam, uint32_t desl, const char *que, uint64_t onde);
bool     xfs_fsb_valido(xvol_t *v, uint64_t fsb);
bool     xfs_tramo_valido(xvol_t *v, uint64_t fsb, uint64_t n);
uint64_t xfs_fsb_setor(xvol_t *v, uint64_t fsb);
int      xfs_ler_setores(xvol_t *v, uint64_t setor, uint32_t n, void *dst);
int      xfs_gravar_setores(xvol_t *v, uint64_t setor, uint32_t n, const void *src);
void     xfs_buf_soltar(xbuf_t *b);
void     xfs_buf_segurar(xbuf_t *b);
int      xfs_buf_ler(xvol_t *v, uint64_t setor, uint32_t tam, xbuf_t **saida);
int      xfs_buf_ler_partes(xvol_t *v, const uint64_t *setores, uint32_t nb, uint32_t tam_b, xbuf_t **saida);
int      xfs_buf_novo(xvol_t *v, uint64_t setor, uint32_t tam, xbuf_t **saida);
void     xfs_buf_invalidar(xvol_t *v, uint64_t setor, uint64_t n);
void     xfs_buf_esquecer_limpos(xvol_t *v);
void     xfs_buf_liberar_todos(xvol_t *v);
int      xfs_inode_ler(xvol_t *v, uint64_t ino, inode_t *i);
void     xfs_inode_soltar(inode_t *i);
int      xfs_bmap(xvol_t *v, inode_t *ino, uint64_t off, xfs_extent_t *e);
void     xfs_ext_ler(const uint8_t *r, xfs_extent_t *e);
uint32_t xfs_da_hash(const uint8_t *n, uint32_t len);
int      xfs_ler_logico(xvol_t *v, inode_t *ino, uint64_t off, uint32_t nb, xbuf_t **saida, uint64_t *prox);
int      xfs_dir_proxima(xvol_t *v, inode_t *dir, uint64_t *pos, dentrada_t *e);
int      xfs_achar_n(xvol_t *v, const char *cam, inode_t *saida, bool seguir, int prof);
int      xfs_dir_buscar(xvol_t *v, inode_t *dir, const char *nome, size_t n, uint64_t *ino);
int      xfs_dir_buscar_bytes(xvol_t *v, inode_t *dir, const uint8_t *nome, uint32_t nl, uint64_t *ino);
int      xfs_nome_para_disco(const char *s, size_t n, uint8_t *out, int max);
int      xfs_ler_sb(xvol_t *v);
int      xfs_bmbt_ler(xvol_t *v, void *ctx, uint64_t fsb, uint32_t nivel, xbuf_t **saida);
int      xfs_dir_bloco(xvol_t *v, inode_t *dir, uint64_t db, xbuf_t **saida, uint32_t *ini, uint32_t *fim, uint64_t *prox);
int      xfs_dir_entrada(xvol_t *v, const uint8_t *b, uint32_t off, uint32_t fim, dentrada_t *e, uint32_t *livre);
int      xfs_sf_entrada(xvol_t *v, inode_t *dir, uint32_t idx, dentrada_t *e, uint64_t *pai);
int      xfs_da_ler(xvol_t *v, inode_t *dir, uint64_t dablk, xbuf_t **saida);
int      xfs_achar(xvol_t *v, const char *rel, inode_t *saida);
uint32_t xfs_data_inode(const inode_t *i, uint32_t desl);
unsigned xfs_tipo_de(const inode_t *i);
int      xfs_ler_ligacao(xvol_t *v, inode_t *i, uint8_t *dst, uint32_t max);

/* ------------------------------------------------------------ xfs_escrita.c (D623, fase 2b) */

/* Al montar para escribir: comprobaciones y estado; libera los inodos desenlazados que dejó un
 * apagado incorrecto. NULL = se puede escribir; si no, el motivo. */
const char *xfs_e_preparar(xvol_t *v);
void xfs_e_liberar(xvol_t *v);
int  xfs_e_desmontar(xvol_t *v);
int  xfs_e_abrir(xvol_t *v, const char *rel, int modo, void *arq, uint32_t *tamanho);
int  xfs_e_escrever(xvol_t *v, void *arq, uint32_t pos, const void *buf, uint32_t n, uint32_t *tamanho);
int  xfs_e_truncar(xvol_t *v, void *arq, uint32_t tamanho);
void xfs_e_fechar(xvol_t *v, void *arq);
int  xfs_e_criar_pasta(xvol_t *v, const char *rel);
int  xfs_e_remover_pasta(xvol_t *v, const char *rel);
int  xfs_e_apagar(xvol_t *v, const char *rel);
int  xfs_e_renomear(xvol_t *v, const char *de, const char *para);
int  xfs_e_fixar_meta(xvol_t *v, const char *rel, int32_t uid, int32_t gid, int32_t modo);
int  xfs_e_fixar_datas(xvol_t *v, const char *rel, uint32_t mod, uint32_t acesso);

/* ------------------------------------------------------------ xfs_diario.c (D623) */

/* Resultado de xfs_diario_reproduzir. */
#define DIARIO_LIMPO        0   /* no había nada que reproducir */
#define DIARIO_REPRODUZIDO  1   /* reproducido: en el disco si se podía escribir, si no en memoria */
#define DIARIO_SO_MEMORIA   2   /* reproducido solo en memoria (falta algo para grabarlo): solo lectura */
#define DIARIO_FALHOU       3   /* no se pudo: se lee el disco tal cual (solo lectura y aviso) */
#define DIARIO_EXTERNO      4   /* diario en otro dispositivo: no se mira */

/* Reproduce el diario. Con "gravar", lo reproducido va al disco y el diario queda limpio (con
 * el registro de desmontar); si no, queda en memoria (sob_*). "motivo" explica un fallo. */
int  xfs_diario_reproduzir(xvol_t *v, bool gravar, char *motivo, size_t max);
void xfs_sob_liberar(xvol_t *v);
void xfs_sob_aplicar(xvol_t *v, uint64_t setor, uint32_t n, uint8_t *dst);
/* Escribe en la cabeza del diario el registro de desmontar (diario limpio). */
int  xfs_diario_desmontar(xvol_t *v);
/* Montaje de escritura con el diario limpio: borra los restos de la vuelta actual tras la cabeza. */
int  xfs_diario_preparar(xvol_t *v);
/* Suma los contadores de los grupos (inodos, libres y bloques libres); *desl = hay desenlazados. */
int  xfs_contadores(xvol_t *v, uint64_t *ic, uint64_t *ifree, uint64_t *fd, bool *desl);
/* Pone la suma CRC32C (y el LSN, si no es 0) de un metadato v5 según su magia. Para los inodos
 * de un búfer de inodos, solo los que se cruzan con [ini, fim). false = tipo desconocido. */
bool xfs_carimbar(xvol_t *v, uint8_t *b, uint32_t tam, uint64_t lsn, uint32_t ini, uint32_t fim);

/* ---- transacciones (D623, fase 2b): una por operación, sin CIL. Los búferes cambiados se
 * registran por trozos de 128 bytes; al confirmar se escribe el registro (o varios, si no cabe en
 * uno), se graba todo en su sitio y la cola del diario pasa a la cabeza. */
#define TX_ICR_MAX 8
typedef struct xtx {
    xbuf_t **bufs;
    uint32_t n, cap;
    struct { uint32_t ag, agbno, len, count, gen; } icr[TX_ICR_MAX];
    uint32_t nicr;
    int64_t  d_fdblocks, d_icount, d_ifree;   /* cambios de los contadores del superbloque */
    bool     liberou;                         /* liberó bloques: ya no se pueden dar para datos */
} xtx_t;
int  xfs_tx_comecar(xvol_t *v);
/* Marca [ini, fim) de un búfer como cambiado en la transacción abierta (lo retiene hasta el final). */
int  xfs_tx_sujar(xvol_t *v, xbuf_t *b, uint32_t ini, uint32_t fim);
int  xfs_tx_ordenado(xvol_t *v, xbuf_t *b);
int  xfs_tx_confirmar(xvol_t *v);
void xfs_tx_abortar(xvol_t *v);

/* Tipos de búfer del diario (blf_flags >> 11). */
#define BLFT_DESCONHECIDO 0
#define BLFT_BTREE        4
#define BLFT_AGF          5
#define BLFT_AGFL         6
#define BLFT_AGI          7
#define BLFT_DINO         8
#define BLFT_SYMLINK      9
#define BLFT_DIR_BLOCO    10
#define BLFT_DIR_DADOS    11
#define BLFT_DIR_LIVRE    12
#define BLFT_DIR_FOLHA1   13
#define BLFT_DIR_FOLHAN   14
#define BLFT_DA_NO        15
#define BLFT_SB           18

#endif
